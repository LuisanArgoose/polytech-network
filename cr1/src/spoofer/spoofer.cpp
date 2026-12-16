/* The program spoofer.cpp */
/* Builds packets with user chosen header fields. ICMP messages are sent
 * through an IPv4 raw socket with IP_HDRINCL, ARP messages through an
 * AF_PACKET raw socket. Sending is bound to one interface.
 */
#include "raw_packet.hpp"

#include <algorithm>
#include <ctime>
#include <getopt.h>
#include <string>
#include <vector>

#include <linux/icmp.h>
#include <linux/if_arp.h>
#include <linux/ip.h>

namespace {

struct Options {
    std::string iface;
    std::string mode;
    unsigned long count;
    unsigned long interval;
    bool force;

    bool hasSource;
    bool hasDestination;
    uint32_t source;
    uint32_t destination;
    unsigned long tos;
    unsigned long ttl;
    unsigned long ipId;
    unsigned long echoId;
    unsigned long sequence;
    std::string payload;

    bool hasSenderIp;
    bool hasSenderMac;
    bool hasTargetIp;
    bool hasTargetMac;
    uint32_t senderIp;
    uint32_t targetIp;
    unsigned char senderMac[6];
    unsigned char targetMac[6];
    bool arpReply;

    Options()
        : iface("eth0"), count(1), interval(200), force(false),
          hasSource(false), hasDestination(false), source(0), destination(0),
          tos(0), ttl(64), ipId(0), echoId(0x4352), sequence(1),
          hasSenderIp(false), hasSenderMac(false), hasTargetIp(false),
          hasTargetMac(false), senderIp(0), targetIp(0), arpReply(false) {
        std::memset(senderMac, 0, sizeof(senderMac));
        std::memset(targetMac, 0, sizeof(targetMac));
    }
};

enum {
    OPT_FORCE = 256,
    OPT_INTERVAL,
    OPT_SRC,
    OPT_DST,
    OPT_TOS,
    OPT_TTL,
    OPT_ID,
    OPT_ECHO_ID,
    OPT_SEQ,
    OPT_PAYLOAD,
    OPT_SENDER_IP,
    OPT_SENDER_MAC,
    OPT_TARGET_IP,
    OPT_TARGET_MAC,
    OPT_OP
};

void usage() {
    std::fprintf(stderr,
        "Usage:\n"
        "  spoofer icmp --src ADDR --dst ADDR [options]\n"
        "  spoofer arp --sender-ip ADDR --sender-mac MAC --target-ip ADDR [options]\n"
        "\n"
        "Common options:\n"
        "  -i, --interface IFACE   interface to send through (default eth0)\n"
        "  -n, --count N           number of packets (default 1)\n"
        "      --interval MS       delay between packets (default 200)\n"
        "      --force             allow a non-veth interface\n"
        "  -h, --help              show this help\n"
        "\n"
        "ICMP options:\n"
        "      --tos N             type of service (default 0)\n"
        "      --ttl N             time to live (default 64)\n"
        "      --id N              IPv4 identification (default 0)\n"
        "      --echo-id N         ICMP echo identifier (default 0x4352)\n"
        "      --seq N             ICMP sequence number (default 1)\n"
        "      --payload TEXT      ICMP payload\n"
        "\n"
        "ARP options:\n"
        "      --sender-ip ADDR    address claimed by the sender\n"
        "      --sender-mac MAC    link-layer address claimed by the sender\n"
        "      --target-ip ADDR    address being asked about\n"
        "      --target-mac MAC    destination MAC (required for a reply)\n"
        "      --op request|reply   ARP operation (default request)\n");
}

unsigned long readNumber(const char *text, const char *option,
                         unsigned long maximum) {
    unsigned long value = 0;

    if (!cr1::parseUnsigned(text, value) || value > maximum) {
        std::fprintf(stderr, "spoofer: invalid value for %s: %s\n", option, text);
        std::exit(EXIT_FAILURE);
    }
    return value;
}

void readIpv4(const char *text, uint32_t &address, const char *option) {
    if (!cr1::parseIpv4(text, address)) {
        std::fprintf(stderr, "spoofer: invalid IPv4 address for %s: %s\n",
                     option, text);
        std::exit(EXIT_FAILURE);
    }
}

void readMac(const char *text, unsigned char mac[6], const char *option) {
    if (!cr1::parseMac(text, mac)) {
        std::fprintf(stderr, "spoofer: invalid MAC address for %s: %s\n",
                     option, text);
        std::exit(EXIT_FAILURE);
    }
}

void sleepMilliseconds(unsigned long milliseconds) {
    struct timespec delay;

    delay.tv_sec = static_cast<time_t>(milliseconds / 1000);
    delay.tv_nsec = static_cast<long>((milliseconds % 1000) * 1000000L);
    while (nanosleep(&delay, &delay) < 0 && errno == EINTR)
        ;
}

} // namespace

void sendIcmp(const Options &options) {
    if (options.payload.size() > 1472)
        cr1::fail("spoofer: ICMP payload is longer than 1472 bytes");

    std::size_t icmpLength = sizeof(struct icmphdr) + options.payload.size();
    std::size_t packetLength = sizeof(struct iphdr) + icmpLength;
    std::vector<unsigned char> packet(packetLength, 0);

    struct iphdr *ip = reinterpret_cast<struct iphdr *>(&packet[0]);
    ip->version = 4;
    ip->ihl = 5;
    ip->tos = static_cast<unsigned char>(options.tos);
    ip->tot_len = htons(static_cast<uint16_t>(packetLength));
    ip->id = htons(static_cast<uint16_t>(options.ipId));
    ip->frag_off = 0;
    ip->ttl = static_cast<unsigned char>(options.ttl);
    ip->protocol = IPPROTO_ICMP;
    ip->saddr = options.source;
    ip->daddr = options.destination;
    ip->check = htons(cr1::checksum16(ip, sizeof(struct iphdr)));

    struct icmphdr *icmp =
        reinterpret_cast<struct icmphdr *>(&packet[sizeof(struct iphdr)]);
    icmp->type = ICMP_ECHO;
    icmp->code = 0;
    icmp->un.echo.id = htons(static_cast<uint16_t>(options.echoId));
    icmp->un.echo.sequence = htons(static_cast<uint16_t>(options.sequence));
    if (!options.payload.empty())
        std::memcpy(reinterpret_cast<unsigned char *>(icmp) + sizeof(struct icmphdr),
                    options.payload.data(), options.payload.size());
    icmp->checksum = htons(cr1::checksum16(icmp, icmpLength));

    int fd = socket(AF_INET, SOCK_RAW, IPPROTO_RAW);
    if (fd < 0)
        cr1::die("socket(AF_INET, SOCK_RAW, IPPROTO_RAW)");

    int enabled = 1;
    if (setsockopt(fd, IPPROTO_IP, IP_HDRINCL, &enabled, sizeof(enabled)) < 0)
        cr1::die("setsockopt(IP_HDRINCL)");
    cr1::bindToDevice(fd, options.iface.c_str());

    struct sockaddr_in destination;
    std::memset(&destination, 0, sizeof(destination));
    destination.sin_family = AF_INET;
    destination.sin_addr.s_addr = options.destination;

    std::printf("icmp: %s -> %s  tos 0x%02lx  ttl %lu  ip-id %lu  echo-id 0x%04lx  seq %lu  payload %lu B  iface %s\n",
                cr1::ipToString(options.source).c_str(),
                cr1::ipToString(options.destination).c_str(),
                options.tos, options.ttl, options.ipId, options.echoId,
                options.sequence, (unsigned long) options.payload.size(),
                options.iface.c_str());

    for (unsigned long i = 0; i < options.count; ++i) {
        ssize_t sent = sendto(fd, &packet[0], packet.size(), 0,
                              reinterpret_cast<struct sockaddr *>(&destination),
                              sizeof(destination));
        if (sent < 0)
            cr1::die("sendto(ICMP)");
        std::printf("sent %lu/%lu: %ld bytes\n",
                    i + 1, options.count, (long) sent);
        if (i + 1 < options.count)
            sleepMilliseconds(options.interval);
    }
    close(fd);
}

void sendArp(const Options &options) {
    const std::size_t frameLength = ETH_HLEN + sizeof(struct arphdr) +
                                    2 * (6 + 4);
    unsigned char frame[ETH_HLEN + sizeof(struct arphdr) + 2 * (6 + 4)];
    unsigned char broadcast[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    const unsigned char *destinationMac =
        options.arpReply ? options.targetMac : broadcast;

    std::memset(frame, 0, sizeof(frame));
    std::memcpy(frame, destinationMac, 6);
    std::memcpy(frame + 6, options.senderMac, 6);
    uint16_t etherType = htons(ETH_P_ARP);
    std::memcpy(frame + 12, &etherType, sizeof(etherType));

    struct arphdr *arp = reinterpret_cast<struct arphdr *>(frame + ETH_HLEN);
    arp->ar_hrd = htons(ARPHRD_ETHER);
    arp->ar_pro = htons(ETH_P_IP);
    arp->ar_hln = 6;
    arp->ar_pln = 4;
    arp->ar_op = htons(options.arpReply ? ARPOP_REPLY : ARPOP_REQUEST);

    unsigned char *senderMac = frame + ETH_HLEN + sizeof(struct arphdr);
    unsigned char *senderIp = senderMac + 6;
    unsigned char *targetMac = senderIp + 4;
    unsigned char *targetIp = targetMac + 6;

    std::memcpy(senderMac, options.senderMac, 6);
    std::memcpy(senderIp, &options.senderIp, 4);
    if (options.arpReply)
        std::memcpy(targetMac, options.targetMac, 6);
    std::memcpy(targetIp, &options.targetIp, 4);

    int fd = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ARP));
    if (fd < 0)
        cr1::die("socket(AF_PACKET, SOCK_RAW, ETH_P_ARP)");
    cr1::bindToDevice(fd, options.iface.c_str());

    unsigned int index = cr1::interfaceIndex(options.iface.c_str());
    struct sockaddr_ll link;
    std::memset(&link, 0, sizeof(link));
    link.sll_family = AF_PACKET;
    link.sll_protocol = htons(ETH_P_ARP);
    link.sll_ifindex = static_cast<int>(index);
    link.sll_halen = 6;
    std::memcpy(link.sll_addr, destinationMac, 6);

    std::printf("arp: %s  %s / %s -> ",
                options.arpReply ? "reply" : "request",
                cr1::ipToString(options.senderIp).c_str(),
                cr1::macToString(options.senderMac).c_str());
    if (options.arpReply)
        std::printf("%s / %s\n",
                    cr1::ipToString(options.targetIp).c_str(),
                    cr1::macToString(options.targetMac).c_str());
    else
        std::printf("who has %s?\n", cr1::ipToString(options.targetIp).c_str());
    std::printf("      iface %s  frame %lu B\n",
                options.iface.c_str(), (unsigned long) frameLength);

    for (unsigned long i = 0; i < options.count; ++i) {
        ssize_t sent = sendto(fd, frame, frameLength, 0,
                              reinterpret_cast<struct sockaddr *>(&link),
                              sizeof(link));
        if (sent < 0)
            cr1::die("sendto(ARP)");
        std::printf("sent %lu/%lu: %ld bytes\n",
                    i + 1, options.count, (long) sent);
        if (i + 1 < options.count)
            sleepMilliseconds(options.interval);
    }
    close(fd);
}

int main(int argc, char *argv[]) {
    Options options;
    int option = 0;

    static const struct option longOptions[] = {
        {"interface", required_argument, NULL, 'i'},
        {"count",     required_argument, NULL, 'n'},
        {"help",      no_argument,       NULL, 'h'},
        {"force",     no_argument,       NULL, OPT_FORCE},
        {"interval",  required_argument, NULL, OPT_INTERVAL},
        {"src",       required_argument, NULL, OPT_SRC},
        {"dst",       required_argument, NULL, OPT_DST},
        {"tos",       required_argument, NULL, OPT_TOS},
        {"ttl",       required_argument, NULL, OPT_TTL},
        {"id",        required_argument, NULL, OPT_ID},
        {"echo-id",   required_argument, NULL, OPT_ECHO_ID},
        {"seq",       required_argument, NULL, OPT_SEQ},
        {"payload",   required_argument, NULL, OPT_PAYLOAD},
        {"sender-ip", required_argument, NULL, OPT_SENDER_IP},
        {"sender-mac", required_argument, NULL, OPT_SENDER_MAC},
        {"target-ip", required_argument, NULL, OPT_TARGET_IP},
        {"target-mac", required_argument, NULL, OPT_TARGET_MAC},
        {"op",        required_argument, NULL, OPT_OP},
        {NULL, 0, NULL, 0}
    };

    while ((option = getopt_long(argc, argv, "i:n:h", longOptions, NULL)) != -1) {
        switch (option) {
            case 'i':
                options.iface = optarg;
                break;
            case 'n':
                options.count = readNumber(optarg, "--count", 1000);
                break;
            case OPT_FORCE:
                options.force = true;
                break;
            case OPT_INTERVAL:
                options.interval = readNumber(optarg, "--interval", 60000);
                break;
            case OPT_SRC:
                readIpv4(optarg, options.source, "--src");
                options.hasSource = true;
                break;
            case OPT_DST:
                readIpv4(optarg, options.destination, "--dst");
                options.hasDestination = true;
                break;
            case OPT_TOS:
                options.tos = readNumber(optarg, "--tos", 255);
                break;
            case OPT_TTL:
                options.ttl = readNumber(optarg, "--ttl", 255);
                break;
            case OPT_ID:
                options.ipId = readNumber(optarg, "--id", 65535);
                break;
            case OPT_ECHO_ID:
                options.echoId = readNumber(optarg, "--echo-id", 65535);
                break;
            case OPT_SEQ:
                options.sequence = readNumber(optarg, "--seq", 65535);
                break;
            case OPT_PAYLOAD:
                options.payload = optarg;
                break;
            case OPT_SENDER_IP:
                readIpv4(optarg, options.senderIp, "--sender-ip");
                options.hasSenderIp = true;
                break;
            case OPT_SENDER_MAC:
                readMac(optarg, options.senderMac, "--sender-mac");
                options.hasSenderMac = true;
                break;
            case OPT_TARGET_IP:
                readIpv4(optarg, options.targetIp, "--target-ip");
                options.hasTargetIp = true;
                break;
            case OPT_TARGET_MAC:
                readMac(optarg, options.targetMac, "--target-mac");
                options.hasTargetMac = true;
                break;
            case OPT_OP:
                if (std::strcmp(optarg, "request") == 0)
                    options.arpReply = false;
                else if (std::strcmp(optarg, "reply") == 0)
                    options.arpReply = true;
                else
                    cr1::fail("spoofer: --op expects request or reply");
                break;
            case 'h':
                usage();
                return 0;
            default:
                usage();
                return 1;
        }
    }

    if (optind >= argc) {
        usage();
        return 1;
    }
    options.mode = argv[optind++];
    if (optind != argc)
        cr1::fail("spoofer: unexpected command line argument");

    if (options.count == 0)
        cr1::fail("spoofer: packet count must be positive");
    if (options.ttl == 0)
        cr1::fail("spoofer: TTL must be positive");

    bool veth = options.iface.compare(0, 4, "veth") == 0;
    if (!veth && !options.force) {
        std::fprintf(stderr,
            "spoofer: %s is not a veth test segment; "
            "use --force only on an isolated lab interface\n",
            options.iface.c_str());
        return 1;
    }
    if (!veth)
        std::fprintf(stderr, "spoofer: forced sending on %s\n",
                     options.iface.c_str());

    if (options.mode == "icmp") {
        if (!options.hasSource || !options.hasDestination)
            cr1::fail("spoofer: icmp mode requires --src and --dst");
        sendIcmp(options);
        return 0;
    }

    if (options.mode == "arp") {
        if (!options.hasSenderIp || !options.hasSenderMac ||
            !options.hasTargetIp)
            cr1::fail("spoofer: arp mode requires --sender-ip, "
                      "--sender-mac and --target-ip");
        if (options.arpReply && !options.hasTargetMac)
            cr1::fail("spoofer: arp reply requires --target-mac");
        sendArp(options);
        return 0;
    }

    cr1::fail("spoofer: unknown mode (expected icmp or arp)");
    return 1;
}
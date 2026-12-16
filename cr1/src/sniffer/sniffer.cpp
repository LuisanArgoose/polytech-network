/* The program sniffer.cpp */
/* Captures Ethernet frames with an AF_PACKET raw socket, parses the
 * L2/L3/L4 headers and prints the fields of ARP, ICMP, UDP and TCP.
 * The protocol to show is selected on the command line.
 */
#include "raw_packet.hpp"

#include <algorithm>
#include <csignal>
#include <ctime>
#include <getopt.h>
#include <string>

#include <linux/icmp.h>
#include <linux/if_arp.h>
#include <linux/ip.h>
#include <linux/tcp.h>
#include <linux/udp.h>

namespace {

enum class Protocol {
    Arp,
    Icmp,
    Udp,
    Tcp,
    All
};

struct Options {
    Protocol protocol;
    std::string iface;
    unsigned long count;
    unsigned long duration;
    bool payload;

    Options() : protocol(Protocol::All), iface("eth0"), count(0),
                duration(0), payload(false) {}
};

volatile sig_atomic_t g_stop = 0;

void handleSignal(int) {
    g_stop = 1;
}

void usage() {
    std::fprintf(stderr,
        "Usage: sniffer <arp|icmp|udp|tcp|all> [options]\n"
        "  -i, --interface IFACE   interface to listen on (default eth0)\n"
        "  -c, --count N           stop after N matching packets\n"
        "  -t, --time SECONDS      stop after the given time\n"
        "  -x, --payload           dump the beginning of the L4 payload\n"
        "  -h, --help              show this help\n");
}

bool protocolFromName(const std::string &name, Protocol &protocol) {
    if (name == "arp") protocol = Protocol::Arp;
    else if (name == "icmp") protocol = Protocol::Icmp;
    else if (name == "udp") protocol = Protocol::Udp;
    else if (name == "tcp") protocol = Protocol::Tcp;
    else if (name == "all") protocol = Protocol::All;
    else return false;
    return true;
}

const char *protocolFilterName(Protocol protocol) {
    switch (protocol) {
        case Protocol::Arp:  return "ARP";
        case Protocol::Icmp: return "ICMP";
        case Protocol::Udp:  return "UDP";
        case Protocol::Tcp:  return "TCP";
        default:             return "ARP, ICMP, UDP, TCP";
    }
}

const char *directionName(unsigned char packetType) {
    return packetType == PACKET_OUTGOING ? "out" : "in";
}

const char *etherTypeName(uint16_t type) {
    switch (type) {
        case ETH_P_IP:     return "IPv4";
        case ETH_P_ARP:    return "ARP";
        case ETH_P_IPV6:   return "IPv6";
        case ETH_P_8021Q:  return "VLAN";
        default:           return "unknown";
    }
}

const char *ipProtocolName(unsigned char protocol) {
    switch (protocol) {
        case IPPROTO_ICMP: return "ICMP";
        case IPPROTO_TCP:  return "TCP";
        case IPPROTO_UDP:  return "UDP";
        case IPPROTO_ICMPV6: return "ICMPv6";
        default:           return "other";
    }
}

const char *icmpTypeName(unsigned char type) {
    switch (type) {
        case 0:  return "echo reply";
        case 3:  return "destination unreachable";
        case 4:  return "source quench";
        case 5:  return "redirect";
        case 8:  return "echo request";
        case 9:  return "router advertisement";
        case 10: return "router solicitation";
        case 11: return "time exceeded";
        case 12: return "parameter problem";
        case 13: return "timestamp request";
        case 14: return "timestamp reply";
        default: return "unknown";
    }
}

const char *icmpCodeName(unsigned char type, unsigned char code) {
    if (type == 3) {
        switch (code) {
            case 0:  return "network unreachable";
            case 1:  return "host unreachable";
            case 2:  return "protocol unreachable";
            case 3:  return "port unreachable";
            case 4:  return "fragmentation needed";
            case 5:  return "source route failed";
            case 13: return "administratively prohibited";
            default: return "other code";
        }
    }
    if (type == 11) {
        switch (code) {
            case 0:  return "ttl exceeded in transit";
            case 1:  return "fragment reassembly time exceeded";
            default: return "other code";
        }
    }
    return NULL;
}

std::string clockText(const struct timespec &ts) {
    struct tm local;
    char buf[32];

    localtime_r(&ts.tv_sec, &local);
    std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d.%03ld",
                  local.tm_hour, local.tm_min, local.tm_sec,
                  ts.tv_nsec / 1000000L);
    return std::string(buf);
}

std::string tcpFlags(const struct tcphdr *tcp) {
    std::string flags;

    if (tcp->fin) flags += "FIN,";
    if (tcp->syn) flags += "SYN,";
    if (tcp->rst) flags += "RST,";
    if (tcp->psh) flags += "PSH,";
    if (tcp->ack) flags += "ACK,";
    if (tcp->urg) flags += "URG,";
    if (tcp->ece) flags += "ECE,";
    if (tcp->cwr) flags += "CWR,";
    if (!flags.empty())
        flags.erase(flags.size() - 1);
    return flags;
}

std::string ipFlags(uint16_t fragmentField) {
    std::string flags;

    if (fragmentField & 0x4000) flags += "DF ";
    if (fragmentField & 0x2000) flags += "MF ";
    if (flags.empty()) flags = "-";
    else flags.erase(flags.size() - 1);
    return flags;
}

void dumpPayload(const unsigned char *payload, std::size_t length) {
    std::size_t shown = std::min<std::size_t>(length, 32);

    if (length == 0) {
        std::printf("              payload 0 B\n");
        return;
    }

    std::printf("              payload %lu B\n", (unsigned long) length);
    for (std::size_t offset = 0; offset < shown; offset += 16) {
        std::size_t chunk = std::min<std::size_t>(16, shown - offset);

        std::printf("              ");
        for (std::size_t i = 0; i < 16; ++i) {
            if (i < chunk)
                std::printf(" %02x", payload[offset + i]);
            else
                std::printf("   ");
        }

        std::printf("  |");
        for (std::size_t i = 0; i < chunk; ++i) {
            unsigned char byte = payload[offset + i];
            std::printf("%c", byte >= 0x20 && byte < 0x7f ? byte : '.');
        }
        std::printf("|\n");
    }
    if (length > shown)
        std::printf("              ...\n");
}

void printArp(const unsigned char *frame, std::size_t length) {
    const std::size_t offset = ETH_HLEN;

    if (length < offset + sizeof(struct arphdr)) {
        std::printf("    ARP       truncated header\n");
        return;
    }

    const struct arphdr *arp =
        reinterpret_cast<const struct arphdr *>(frame + offset);
    unsigned int hlen = arp->ar_hln;
    unsigned int plen = arp->ar_pln;
    const char *opName = "other";

    switch (ntohs(arp->ar_op)) {
        case ARPOP_REQUEST:  opName = "request"; break;
        case ARPOP_REPLY:    opName = "reply";   break;
        case ARPOP_RREQUEST: opName = "RARP request"; break;
        case ARPOP_RREPLY:   opName = "RARP reply";   break;
    }

    std::printf("    ARP       %s  htype %u  ptype 0x%04x  hlen %u  plen %u\n",
                opName, ntohs(arp->ar_hrd), ntohs(arp->ar_pro), hlen, plen);

    const std::size_t addresses = offset + sizeof(struct arphdr);
    if (hlen != 6 || plen != 4 ||
        length < addresses + 2 * (hlen + plen)) {
        std::printf("    ARP       addresses truncated\n");
        return;
    }

    const unsigned char *cursor = frame + addresses;
    const unsigned char *senderMac = cursor;
    const unsigned char *senderIp = senderMac + hlen;
    const unsigned char *targetMac = senderIp + plen;
    const unsigned char *targetIp = targetMac + hlen;
    uint32_t sender = 0;
    uint32_t target = 0;

    std::memcpy(&sender, senderIp, sizeof(sender));
    std::memcpy(&target, targetIp, sizeof(target));

    std::printf("              sender %s / %s\n",
                cr1::ipToString(sender).c_str(),
                cr1::macToString(senderMac).c_str());
    std::printf("              target %s / %s\n",
                cr1::ipToString(target).c_str(),
                cr1::macToString(targetMac).c_str());
}

void printIcmp(const unsigned char *frame, std::size_t offset,
               std::size_t length, std::size_t ipPayload, bool showPayload) {
    if (length < offset + sizeof(struct icmphdr)) {
        std::printf("    ICMP      truncated header\n");
        return;
    }

    const struct icmphdr *icmp =
        reinterpret_cast<const struct icmphdr *>(frame + offset);
    const char *codeName = icmpCodeName(icmp->type, icmp->code);

    std::printf("    ICMP      %s  type %u  code %u",
                icmpTypeName(icmp->type), icmp->type, icmp->code);
    if (codeName != NULL)
        std::printf(" (%s)", codeName);
    std::printf("  cksum 0x%04x\n", ntohs(icmp->checksum));

    if (icmp->type == 0 || icmp->type == 8 ||
        icmp->type == 13 || icmp->type == 14) {
        std::printf("              id 0x%04x  seq %u\n",
                    ntohs(icmp->un.echo.id),
                    ntohs(icmp->un.echo.sequence));
    } else {
        uint32_t rest = 0;
        std::memcpy(&rest, frame + offset + 4, sizeof(rest));
        std::printf("              rest 0x%08x\n",
                    static_cast<unsigned int>(ntohl(rest)));
    }

    if (ipPayload > sizeof(struct icmphdr)) {
        std::size_t payload = ipPayload - sizeof(struct icmphdr);
        std::size_t available = length > offset + sizeof(struct icmphdr) ?
            length - offset - sizeof(struct icmphdr) : 0;
        payload = std::min(payload, available);
        if (showPayload)
            dumpPayload(frame + offset + sizeof(struct icmphdr), payload);
        else
            std::printf("              payload %lu B\n", (unsigned long) payload);
    }
}

void printUdp(const unsigned char *frame, std::size_t offset,
              std::size_t length, bool showPayload) {
    if (length < offset + sizeof(struct udphdr)) {
        std::printf("    UDP       truncated header\n");
        return;
    }

    const struct udphdr *udp =
        reinterpret_cast<const struct udphdr *>(frame + offset);
    unsigned int udpLength = ntohs(udp->len);

    std::printf("    UDP       src %u -> dst %u  len %u  cksum 0x%04x\n",
                ntohs(udp->source), ntohs(udp->dest), udpLength,
                ntohs(udp->check));

    if (udpLength > sizeof(struct udphdr)) {
        std::size_t payload = udpLength - sizeof(struct udphdr);
        std::size_t available = length > offset + sizeof(struct udphdr) ?
            length - offset - sizeof(struct udphdr) : 0;
        payload = std::min(payload, available);
        if (showPayload)
            dumpPayload(frame + offset + sizeof(struct udphdr), payload);
        else
            std::printf("              payload %lu B\n", (unsigned long) payload);
    }
}

void printTcp(const unsigned char *frame, std::size_t offset,
              std::size_t length, std::size_t ipPayload, bool showPayload) {
    if (length < offset + sizeof(struct tcphdr)) {
        std::printf("    TCP       truncated header\n");
        return;
    }

    const struct tcphdr *tcp =
        reinterpret_cast<const struct tcphdr *>(frame + offset);
    unsigned int headerLength = tcp->doff * 4;
    std::size_t payload = 0;

    if (ipPayload > headerLength)
        payload = ipPayload - headerLength;
    if (length > offset + headerLength)
        payload = std::min(payload, length - offset - headerLength);

    std::printf("    TCP       src %u -> dst %u  seq %lu  ack %lu\n",
                ntohs(tcp->source), ntohs(tcp->dest),
                (unsigned long) ntohl(tcp->seq),
                (unsigned long) ntohl(tcp->ack_seq));
    std::printf("              flags %s  win %u  hdr %u  len %lu  cksum 0x%04x\n",
                tcpFlags(tcp).c_str(), ntohs(tcp->window), headerLength,
                (unsigned long) payload, ntohs(tcp->check));

    if (showPayload && payload > 0 && headerLength >= sizeof(struct tcphdr))
        dumpPayload(frame + offset + headerLength, payload);
}

bool classify(const unsigned char *frame, std::size_t length,
              Protocol &protocol) {
    if (length < ETH_HLEN)
        return false;

    const struct ethhdr *eth =
        reinterpret_cast<const struct ethhdr *>(frame);
    uint16_t type = ntohs(eth->h_proto);

    if (type == ETH_P_ARP) {
        protocol = Protocol::Arp;
        return true;
    }
    if (type != ETH_P_IP || length < ETH_HLEN + sizeof(struct iphdr))
        return false;

    const struct iphdr *ip =
        reinterpret_cast<const struct iphdr *>(frame + ETH_HLEN);
    if (ip->version != 4 || ip->ihl < 5)
        return false;

    switch (ip->protocol) {
        case IPPROTO_ICMP: protocol = Protocol::Icmp; return true;
        case IPPROTO_UDP:  protocol = Protocol::Udp;  return true;
        case IPPROTO_TCP:  protocol = Protocol::Tcp;  return true;
        default: return false;
    }
}

void printFrame(const unsigned char *frame, std::size_t length,
                const struct sockaddr_ll &from, const Options &options,
                unsigned long number) {
    struct timespec now;
    clock_gettime(CLOCK_REALTIME, &now);

    const struct ethhdr *eth =
        reinterpret_cast<const struct ethhdr *>(frame);
    uint16_t type = ntohs(eth->h_proto);

    std::printf("[%lu] %s  %s  %lu B\n", number,
                clockText(now).c_str(), directionName(from.sll_pkttype),
                (unsigned long) length);
    std::printf("    Ethernet  src %s -> dst %s  type 0x%04x (%s)\n",
                cr1::macToString(eth->h_source).c_str(),
                cr1::macToString(eth->h_dest).c_str(),
                type, etherTypeName(type));

    if (type == ETH_P_ARP) {
        printArp(frame, length);
        return;
    }
    if (type != ETH_P_IP || length < ETH_HLEN + sizeof(struct iphdr)) {
        std::printf("    IPv4      truncated header\n");
        return;
    }

    const struct iphdr *ip =
        reinterpret_cast<const struct iphdr *>(frame + ETH_HLEN);
    std::size_t headerLength = ip->ihl * 4;
    unsigned int totalLength = ntohs(ip->tot_len);
    std::size_t offset = ETH_HLEN + headerLength;
    std::size_t ipPayload = totalLength > headerLength ?
        totalLength - headerLength : 0;
    uint16_t fragmentField = ntohs(ip->frag_off);

    std::printf("    IPv4      src %s -> dst %s\n",
                cr1::ipToString(ip->saddr).c_str(),
                cr1::ipToString(ip->daddr).c_str());
    std::printf("              ver %u  ihl %u  tos 0x%02x  len %u  id 0x%04x  flags %s  frag offset %u\n",
                ip->version, ip->ihl, ip->tos, totalLength,
                ntohs(ip->id), ipFlags(fragmentField).c_str(),
                fragmentField & 0x1fff);
    std::printf("              ttl %u  proto %u (%s)  cksum 0x%04x\n",
                ip->ttl, ip->protocol, ipProtocolName(ip->protocol),
                ntohs(ip->check));

    if (headerLength < sizeof(struct iphdr) || length < offset) {
        std::printf("    L4        truncated header\n");
        return;
    }

    if ((fragmentField & 0x1fff) != 0) {
        std::printf("    L4        non-first fragment, header is in the first fragment\n");
        return;
    }

    switch (ip->protocol) {
        case IPPROTO_ICMP:
            printIcmp(frame, offset, length, ipPayload, options.payload);
            break;
        case IPPROTO_UDP:
            printUdp(frame, offset, length, options.payload);
            break;
        case IPPROTO_TCP:
            printTcp(frame, offset, length, ipPayload, options.payload);
            break;
        default:
            std::printf("    L4        protocol %u is not parsed\n", ip->protocol);
            break;
    }
}

} // namespace

int main(int argc, char *argv[]) {
    Options options;
    int option = 0;

    static const struct option longOptions[] = {
        {"interface", required_argument, NULL, 'i'},
        {"count",     required_argument, NULL, 'c'},
        {"time",      required_argument, NULL, 't'},
        {"payload",   no_argument,       NULL, 'x'},
        {"help",      no_argument,       NULL, 'h'},
        {NULL, 0, NULL, 0}
    };

    while ((option = getopt_long(argc, argv, "i:c:t:xh", longOptions, NULL)) != -1) {
        switch (option) {
            case 'i':
                options.iface = optarg;
                break;
            case 'c':
                if (!cr1::parseUnsigned(optarg, options.count))
                    cr1::fail("sniffer: invalid packet count");
                break;
            case 't':
                if (!cr1::parseUnsigned(optarg, options.duration))
                    cr1::fail("sniffer: invalid time limit");
                break;
            case 'x':
                options.payload = true;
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
    if (!protocolFromName(argv[optind], options.protocol))
        cr1::fail("sniffer: unknown protocol (expected arp, icmp, udp, tcp or all)");

    int fd = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
    if (fd < 0)
        cr1::die("socket(AF_PACKET, SOCK_RAW)");

    unsigned int index = cr1::interfaceIndex(options.iface.c_str());
    cr1::bindToDevice(fd, options.iface.c_str());

    struct sockaddr_ll endpoint;
    std::memset(&endpoint, 0, sizeof(endpoint));
    endpoint.sll_family = AF_PACKET;
    endpoint.sll_protocol = htons(ETH_P_ALL);
    endpoint.sll_ifindex = static_cast<int>(index);
    if (bind(fd, reinterpret_cast<struct sockaddr *>(&endpoint),
             sizeof(endpoint)) < 0)
        cr1::die("bind(AF_PACKET)");

    struct packet_mreq membership;
    std::memset(&membership, 0, sizeof(membership));
    membership.mr_ifindex = static_cast<int>(index);
    membership.mr_type = PACKET_MR_PROMISC;
    if (setsockopt(fd, SOL_PACKET, PACKET_ADD_MEMBERSHIP,
                   &membership, sizeof(membership)) < 0)
        std::fprintf(stderr, "sniffer: promiscuous mode is not enabled: %s\n",
                     std::strerror(errno));

    int receiveBuffer = 1 << 20;
    if (setsockopt(fd, SOL_SOCKET, SO_RCVBUF,
                   &receiveBuffer, sizeof(receiveBuffer)) < 0)
        std::fprintf(stderr, "sniffer: SO_RCVBUF is not changed: %s\n",
                     std::strerror(errno));

    struct timeval timeout;
    timeout.tv_sec = 0;
    timeout.tv_usec = 500000;
    if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO,
                   &timeout, sizeof(timeout)) < 0)
        cr1::die("setsockopt(SO_RCVTIMEO)");

    struct sigaction action;
    std::memset(&action, 0, sizeof(action));
    action.sa_handler = handleSignal;
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGTERM, &action, NULL);

    std::printf("sniffer: %s on %s; press Ctrl+C to stop\n",
                protocolFilterName(options.protocol), options.iface.c_str());

    unsigned char buffer[65536];
    unsigned long printed = 0;
    unsigned long skipped = 0;
    unsigned long arpCount = 0;
    unsigned long icmpCount = 0;
    unsigned long udpCount = 0;
    unsigned long tcpCount = 0;
    struct timespec start;
    clock_gettime(CLOCK_MONOTONIC, &start);

    while (!g_stop) {
        if (options.count > 0 && printed >= options.count)
            break;

        if (options.duration > 0) {
            struct timespec now;
            clock_gettime(CLOCK_MONOTONIC, &now);
            if (now.tv_sec - start.tv_sec >= (time_t) options.duration)
                break;
        }

        struct sockaddr_ll from;
        socklen_t fromLength = sizeof(from);
        std::memset(&from, 0, sizeof(from));
        ssize_t received = recvfrom(fd, buffer, sizeof(buffer), 0,
                                    reinterpret_cast<struct sockaddr *>(&from),
                                    &fromLength);
        if (received < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
                continue;
            cr1::die("recvfrom");
        }

        Protocol found;
        if (!classify(buffer, static_cast<std::size_t>(received), found)) {
            ++skipped;
            continue;
        }
        if (options.protocol != Protocol::All && found != options.protocol) {
            ++skipped;
            continue;
        }

        ++printed;
        switch (found) {
            case Protocol::Arp:  ++arpCount;  break;
            case Protocol::Icmp: ++icmpCount; break;
            case Protocol::Udp:  ++udpCount;  break;
            case Protocol::Tcp:  ++tcpCount;  break;
            default: break;
        }
        printFrame(buffer, static_cast<std::size_t>(received),
                   from, options, printed);
    }

    close(fd);
    std::printf("summary: %lu packets (ARP %lu, ICMP %lu, UDP %lu, TCP %lu), skipped %lu\n",
                printed, arpCount, icmpCount, udpCount, tcpCount, skipped);
    return 0;
}
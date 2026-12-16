#ifndef CR1_RAW_PACKET_HPP
#define CR1_RAW_PACKET_HPP

#include <arpa/inet.h>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <linux/if_ether.h>
#include <linux/if_packet.h>

namespace cr1 {

inline void die(const char *what) {
    std::fprintf(stderr, "%s: %s\n", what, std::strerror(errno));
    std::exit(EXIT_FAILURE);
}

inline void fail(const char *message) {
    std::fprintf(stderr, "%s\n", message);
    std::exit(EXIT_FAILURE);
}

// Internet checksum (RFC 1071). The function works on a byte stream,
// so it is suitable for IPv4, ICMP, UDP and TCP headers.
inline uint16_t checksum16(const void *data, std::size_t length) {
    const unsigned char *bytes = static_cast<const unsigned char *>(data);
    uint32_t sum = 0;

    while (length > 1) {
        sum += (static_cast<uint32_t>(bytes[0]) << 8) | bytes[1];
        bytes += 2;
        length -= 2;
    }
    if (length == 1)
        sum += static_cast<uint32_t>(bytes[0]) << 8;

    while ((sum >> 16) != 0)
        sum = (sum & 0xffffu) + (sum >> 16);

    return static_cast<uint16_t>(~sum);
}

inline std::string macToString(const unsigned char *mac) {
    char buf[18];
    std::snprintf(buf, sizeof(buf), "%02x:%02x:%02x:%02x:%02x:%02x",
                  mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return std::string(buf);
}

inline bool parseMac(const char *text, unsigned char mac[6]) {
    unsigned int value[6];
    char tail = 0;

    if (std::sscanf(text, "%x:%x:%x:%x:%x:%x%c",
                    &value[0], &value[1], &value[2],
                    &value[3], &value[4], &value[5], &tail) != 6)
        return false;

    for (int i = 0; i < 6; ++i) {
        if (value[i] > 255)
            return false;
        mac[i] = static_cast<unsigned char>(value[i]);
    }
    return true;
}

inline std::string ipToString(uint32_t address) {
    struct in_addr addr;
    char buf[INET_ADDRSTRLEN];

    addr.s_addr = address;
    if (inet_ntop(AF_INET, &addr, buf, sizeof(buf)) == NULL)
        return std::string("?");
    return std::string(buf);
}

inline bool parseIpv4(const char *text, uint32_t &address) {
    return inet_pton(AF_INET, text, &address) == 1;
}

inline unsigned int interfaceIndex(const char *name) {
    unsigned int index = if_nametoindex(name);
    if (index == 0)
        die("if_nametoindex");
    return index;
}

inline void bindToDevice(int fd, const char *name) {
    if (setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE,
                   name, std::strlen(name) + 1) < 0)
        die("setsockopt(SO_BINDTODEVICE)");
}

inline bool parseUnsigned(const char *text, unsigned long &value, int base = 10) {
    char *end = NULL;
    errno = 0;
    value = std::strtoul(text, &end, base);
    return errno == 0 && end != NULL && *end == '\0';
}

} // namespace cr1

#endif
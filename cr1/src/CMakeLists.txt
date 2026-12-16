cmake_minimum_required(VERSION 3.16)
project(cr1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_compile_options(-Wall)

# Sniffer: AF_PACKET raw socket, ARP/ICMP/UDP/TCP selected on the command line
add_executable(sniffer sniffer/sniffer.cpp)
target_include_directories(sniffer PRIVATE common)

# Spoofer: crafted ICMP over an IP raw socket and crafted ARP over AF_PACKET
add_executable(spoofer spoofer/spoofer.cpp)
target_include_directories(spoofer PRIVATE common)
cmake_minimum_required(VERSION 3.16)
project(pr1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_compile_options(-Wall)

# Step 2: socket pair between related processes
add_executable(socketpair socketpair/socketpair.cpp)

# Steps 3 and 5: echo server and client, UNIX domain sockets;
# the server prints every request received from a client
add_executable(echo_server echo/echo_server.cpp)
add_executable(echo_client echo/echo_client.cpp)

# Step 4: Internet domain, connection oriented
add_executable(sock_c_i_srv inet/sock_c_i_srv.cpp)
target_include_directories(sock_c_i_srv PRIVATE common)
add_executable(sock_c_i_clt inet/sock_c_i_clt.cpp)
target_include_directories(sock_c_i_clt PRIVATE common)

# The same pair for UNIX domain, connection oriented
add_executable(sock_c_u_srv unix/sock_c_u_srv.cpp)
add_executable(sock_c_u_clt unix/sock_c_u_clt.cpp)

# Host and service database lookups
add_executable(get_host lookup/get_host.cpp)
add_executable(get_serv lookup/get_serv.cpp)
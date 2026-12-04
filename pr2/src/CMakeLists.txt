cmake_minimum_required(VERSION 3.16)
project(pr2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_compile_options(-Wall)

# Step 2: the iterative server from the lab manual
add_executable(server_game server_game.cpp)

# Step 8: the same game, one process per connection (concurrent schema)
add_executable(server_game_multi server_game_multi.cpp)
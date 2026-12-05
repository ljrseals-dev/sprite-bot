cmake_minimum_required(VERSION 3.24)
project(sprite_bot VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)
FetchContent_Declare(json URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz)
# stb is header-only; pin GIT_TAG to a commit hash once you pick one.
FetchContent_Declare(stb GIT_REPOSITORY https://github.com/nothings/stb.git GIT_TAG master GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(json stb)

add_executable(sprite-bot src/main.cpp)
target_include_directories(sprite-bot SYSTEM PRIVATE ${stb_SOURCE_DIR})
target_link_libraries(sprite-bot PRIVATE nlohmann_json::nlohmann_json)
target_compile_options(sprite-bot PRIVATE -Wall -Wextra -Wpedantic)

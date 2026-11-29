cmake_minimum_required(VERSION 3.16)

project(lift6502 VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_executable(lift6502 src/main.cpp)

if(MSVC)
    target_compile_options(lift6502 PRIVATE /W4 /permissive-)
else()
    target_compile_options(lift6502 PRIVATE -Wall -Wextra -Wpedantic)
endif()

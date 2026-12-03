cmake_minimum_required(VERSION 3.16)

project(lift6502 VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_library(lift6502_core STATIC
    src/cfg.cpp
    src/cpu_state.cpp
    src/image.cpp
    src/instruction.cpp
    src/interpreter.cpp
)

target_include_directories(lift6502_core PUBLIC include)

add_executable(lift6502 src/main.cpp)
target_link_libraries(lift6502 PRIVATE lift6502_core)

foreach(target lift6502_core lift6502)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endforeach()

cmake_minimum_required(VERSION 3.16)

project(lift6502 VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(LLVM REQUIRED CONFIG)
message(STATUS "Using LLVM ${LLVM_PACKAGE_VERSION} from ${LLVM_DIR}")
separate_arguments(LLVM_DEFINITIONS_LIST NATIVE_COMMAND ${LLVM_DEFINITIONS})

# distro packages ship one big libLLVM, a build from source usually only has the static libs
if(TARGET LLVM)
    set(LLVM_LIBS LLVM)
else()
    llvm_map_components_to_libnames(LLVM_LIBS core support orcjit native passes)
endif()

add_library(lift6502_core STATIC
    src/cfg.cpp
    src/cpu_state.cpp
    src/image.cpp
    src/instruction.cpp
    src/interpreter.cpp
    src/jit.cpp
    src/lifter.cpp
    src/optimizer.cpp
)

target_include_directories(lift6502_core PUBLIC include)
target_include_directories(lift6502_core SYSTEM PUBLIC ${LLVM_INCLUDE_DIRS})
target_compile_definitions(lift6502_core PUBLIC ${LLVM_DEFINITIONS_LIST})
target_link_libraries(lift6502_core PUBLIC ${LLVM_LIBS})

add_executable(lift6502 src/main.cpp)
target_link_libraries(lift6502 PRIVATE lift6502_core)

foreach(target lift6502_core lift6502)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endforeach()

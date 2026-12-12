#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

// the order here has to match the %cpu struct in the lifter and runtime/runtime.c
struct CPUState {
    std::uint8_t a = 0;
    std::uint8_t x = 0;
    std::uint8_t y = 0;
    std::uint8_t sp = 0xFD;

    // flags are split up, each one is 0 or 1
    std::uint8_t carry = 0;
    std::uint8_t zero = 0;
    std::uint8_t interrupt = 1;
    std::uint8_t decimal = 0;
    std::uint8_t overflow = 0;
    std::uint8_t negative = 0;

    bool operator==(const CPUState&) const = default;

    std::uint8_t status() const;
    void set_status(std::uint8_t val);
    std::string to_string() const;
};

using Memory = std::array<std::uint8_t, 0x10000>;

namespace StatusBit {
    constexpr std::uint8_t carry = 1U << 0;
    constexpr std::uint8_t zero = 1U << 1;
    constexpr std::uint8_t interrupt = 1U << 2;
    constexpr std::uint8_t decimal = 1U << 3;
    constexpr std::uint8_t brk = 1U << 4;
    constexpr std::uint8_t unused = 1U << 5;
    constexpr std::uint8_t overflow = 1U << 6;
    constexpr std::uint8_t negative = 1U << 7;
}

// how a run ended. The low 16 bits are the PC, anything above is the reason for stopping,
// so lifted functions can return either a plain PC (keep going) or a stop through every caller
namespace Stop {
    constexpr std::uint32_t brk = 0x10000;
    // PC isn't something we lifted: unofficial opcode, outside of the image or an unknown indirect target
    constexpr std::uint32_t unresolved = 0x20000;
    // jump or branch to itself, nothing would ever change again without interrupts
    constexpr std::uint32_t trap = 0x30000;
    // only the interpreter has a limit
    constexpr std::uint32_t step_limit = 0x40000;

    // RTS out of the entry point ends up here
    constexpr std::uint16_t return_address = 0x0000;
}

// puts Stop::return_address on the stack so the program can RTS out
void push_return_address(CPUState& state, Memory& memory);

std::string describe_stop(std::uint32_t stop);

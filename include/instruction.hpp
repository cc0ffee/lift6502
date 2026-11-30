#pragma once
#include "image.hpp"
#include "opcodes.hpp"
#include <cstdint>
#include <optional>

struct Instruction {
    std::uint16_t address = 0;
    Opcode opcode{};
    std::uint16_t operand = 0;

    // address of the instruction right after this one
    std::uint16_t next() const { return static_cast<std::uint16_t>(address + opcode.length); }
};

// nullopt if the opcode is unofficial or the bytes run off the image
std::optional<Instruction> decode(const Image& image, std::uint16_t addr);

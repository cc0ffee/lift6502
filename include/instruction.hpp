#pragma once
#include "image.hpp"
#include "opcodes.hpp"
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>

struct Instruction {
    std::uint16_t address = 0;
    Opcode opcode{};
    std::uint16_t operand = 0;

    // address of the instruction right after this one
    std::uint16_t next() const { return static_cast<std::uint16_t>(address + opcode.length); }

    // where a branch, JMP or JSR goes (not useful for JMP indirect)
    std::uint16_t target() const;

    bool is_branch() const { return opcode.mode == AddressingMode::Relative; }
    // anything that execution doesn't just fall through
    bool ends_block() const;

    std::string to_string() const;
};

// nullopt if the opcode is unofficial or the bytes run off the image
std::optional<Instruction> decode(const Image& image, std::uint16_t addr);

void print_disassembly(std::ostream& out, const Image& image);

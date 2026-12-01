#include "instruction.hpp"
#include <format>
#include <ostream>

std::uint16_t Instruction::target() const {
    if (is_branch()) {
        return static_cast<std::uint16_t>(next() + static_cast<std::int8_t>(operand));
    }

    return operand;
}

bool Instruction::ends_block() const {
    switch (opcode.operation) {
        case Operation::JMP:
        case Operation::JSR:
        case Operation::RTS:
        case Operation::RTI:
        case Operation::BRK:
            return true;
        default:
            return is_branch();
    }
}

std::string Instruction::to_string() const {
    const std::string name(opcode.name);

    switch (opcode.mode) {
        case AddressingMode::Implied:
            return name;
        case AddressingMode::Accumulator:
            return name + " A";
        case AddressingMode::Immediate:
            return std::format("{} #${:02X}", name, operand);
        case AddressingMode::ZeroPage:
            return std::format("{} ${:02X}", name, operand);
        case AddressingMode::ZeroPageX:
            return std::format("{} ${:02X},X", name, operand);
        case AddressingMode::ZeroPageY:
            return std::format("{} ${:02X},Y", name, operand);
        case AddressingMode::Relative:
        case AddressingMode::Absolute:
            return std::format("{} ${:04X}", name, target());
        case AddressingMode::AbsoluteX:
            return std::format("{} ${:04X},X", name, operand);
        case AddressingMode::AbsoluteY:
            return std::format("{} ${:04X},Y", name, operand);
        case AddressingMode::Indirect:
            return std::format("{} (${:04X})", name, operand);
        case AddressingMode::IndexedIndirect:
            return std::format("{} (${:02X},X)", name, operand);
        case AddressingMode::IndirectIndexed:
            return std::format("{} (${:02X}),Y", name, operand);
    }

    return name;
}

std::optional<Instruction> decode(const Image& image, std::uint16_t addr) {
    const auto code = image.read(addr);

    if (!code) {
        return std::nullopt;
    }

    Instruction instruction{addr, opcode_table[*code], 0};

    if (instruction.opcode.operation == Operation::Invalid) {
        return std::nullopt;
    }

    for (int i = 1; i < instruction.opcode.length; ++i) {
        const auto byte = image.read(static_cast<std::uint16_t>(addr + i));

        if (!byte) {
            return std::nullopt;
        }

        instruction.operand |= static_cast<std::uint16_t>(*byte << (8 * (i - 1)));
    }

    return instruction;
}

void print_disassembly(std::ostream& out, const Image& image) {
    std::size_t offset = 0;

    while (offset < image.data().size()) {
        const auto addr = static_cast<std::uint16_t>(image.base() + offset);
        const auto instruction = decode(image, addr);
        const int length = instruction ? instruction->opcode.length : 1;

        std::string bytes;
        for (int i = 0; i < length; ++i) {
            bytes += std::format("{:02X} ", image.data()[offset + i]);
        }

        const std::string text = instruction ? instruction->to_string() : std::format(".byte ${:02X}", image.data()[offset]);
        out << std::format("{:04X}: {:<10}{}\n", addr, bytes, text);

        offset += length;
    }
}

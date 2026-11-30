#include "instruction.hpp"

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

#include "cfg.hpp"
#include <format>
#include <ostream>

ControlFlow::ControlFlow(const Image& image, const std::vector<std::uint16_t>& entries) : image_(image), entry_(entries.at(0)) {
    std::vector<std::uint16_t> worklist = entries;

    while (!worklist.empty()) {
        const std::uint16_t entry = worklist.back();
        worklist.pop_back();

        if (functions_.contains(entry)) {
            continue;
        }

        const Function& function = functions_[entry] = explore(entry);

        for (const std::uint16_t target : function.calls) {
            // calls out of the image (KERNAL routines etc.) have nothing to lift
            if (image_.contains(target)) {
                worklist.push_back(target);
            }
        }
    }
}

// where execution can go after the instruction, as far as we can tell statically
static std::vector<std::uint16_t> find_successors(const Instruction& instruction) {
    switch (instruction.opcode.operation) {
        case Operation::JMP:
            // the pointer for JMP ($xxxx) is only known at runtime
            if (instruction.opcode.mode == AddressingMode::Indirect) {
                return {};
            }
            return {instruction.target()};
        case Operation::RTS:
        case Operation::RTI:
        case Operation::BRK:
            return {};
        default:
            break;
    }

    if (instruction.is_branch()) {
        return {instruction.target(), instruction.next()};
    }

    return {instruction.next()};
}

Function ControlFlow::explore(std::uint16_t entry) const {
    Function function;
    function.entry = entry;

    // first pass: follow every path, collecting instructions and where blocks have to start
    std::map<std::uint16_t, Instruction> instructions;
    std::set<std::uint16_t> leaders{entry};
    std::vector<std::uint16_t> worklist{entry};

    while (!worklist.empty()) {
        const std::uint16_t addr = worklist.back();
        worklist.pop_back();

        if (instructions.contains(addr)) {
            continue;
        }

        const auto instruction = decode(image_, addr);

        if (!instruction) {
            leaders.insert(addr);
            continue;
        }

        instructions[addr] = *instruction;

        if (instruction->opcode.operation == Operation::JSR) {
            function.calls.insert(instruction->target());
        }

        for (const std::uint16_t successor : find_successors(*instruction)) {
            if (instruction->ends_block()) {
                leaders.insert(successor);
            }
            worklist.push_back(successor);
        }
    }

    // second pass: cut the instructions into blocks at the leaders
    for (const std::uint16_t leader : leaders) {
        BasicBlock block;
        block.start = leader;

        std::uint16_t addr = leader;

        while (instructions.contains(addr)) {
            const Instruction& instruction = instructions.at(addr);
            block.instructions.push_back(instruction);
            addr = instruction.next();

            if (instruction.ends_block() || leaders.contains(addr)) {
                block.successors = find_successors(instruction);
                break;
            }
        }

        function.blocks[leader] = std::move(block);
    }

    return function;
}

static bool writes_memory(const Instruction& instruction) {
    switch (instruction.opcode.operation) {
        case Operation::STA:
        case Operation::STX:
        case Operation::STY:
        case Operation::INC:
        case Operation::DEC:
        case Operation::ASL:
        case Operation::LSR:
        case Operation::ROL:
        case Operation::ROR:
            return true;
        default:
            return false;
    }
}

std::vector<Instruction> ControlFlow::find_self_modifying() const {
    std::set<std::uint16_t> code;
    // by address, the same instruction can be in more than one function
    std::map<std::uint16_t, Instruction> stores;

    for (const auto& [entry, function] : functions_) {
        for (const auto& [start, block] : function.blocks) {
            for (const Instruction& instruction : block.instructions) {
                for (int i = 0; i < instruction.opcode.length; ++i) {
                    code.insert(static_cast<std::uint16_t>(instruction.address + i));
                }

                const AddressingMode mode = instruction.opcode.mode;
                if (writes_memory(instruction) && (mode == AddressingMode::Absolute || mode == AddressingMode::ZeroPage)) {
                    stores[instruction.address] = instruction;
                }
            }
        }
    }

    std::vector<Instruction> result;
    for (const auto& [addr, instruction] : stores) {
        if (code.contains(instruction.operand)) {
            result.push_back(instruction);
        }
    }

    return result;
}

void ControlFlow::print(std::ostream& out) const {
    for (const auto& [entry, function] : functions_) {
        out << std::format("sub_{:04X}:\n", entry);

        for (const auto& [start, block] : function.blocks) {
            out << std::format("  block_{:04X}:\n", start);

            for (const Instruction& instruction : block.instructions) {
                out << std::format("    {:04X}: {}\n", instruction.address, instruction.to_string());
            }

            if (block.instructions.empty()) {
                out << "    (can't decode)\n";
            }

            if (!block.successors.empty()) {
                out << "    ->";
                for (const std::uint16_t successor : block.successors) {
                    out << std::format(" block_{:04X}", successor);
                }
                out << '\n';
            }
        }

        out << '\n';
    }
}

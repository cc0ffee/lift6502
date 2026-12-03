#include "interpreter.hpp"

Interpreter::Interpreter(CPUState& state, Memory& memory, std::uint16_t pc) : state_(state), memory_(memory), pc_(pc) {}

std::uint16_t Interpreter::read16(std::uint16_t addr) const {
    return static_cast<std::uint16_t>(memory_[addr] | (memory_[static_cast<std::uint16_t>(addr + 1)] << 8));
}

std::uint16_t Interpreter::read16_zero_page(std::uint8_t addr) const {
    return static_cast<std::uint16_t>(memory_[addr] | (memory_[static_cast<std::uint8_t>(addr + 1)] << 8));
}

void Interpreter::update_nz_flags(std::uint8_t val) {
    state_.zero = val == 0;
    state_.negative = val >> 7;
}

void Interpreter::compare_register(std::uint8_t reg, std::uint8_t val) {
    state_.carry = reg >= val;
    update_nz_flags(static_cast<std::uint8_t>(reg - val));
}

void Interpreter::op_adc(std::uint8_t val) {
    const std::uint8_t a = state_.a;
    const int sum = a + val + state_.carry;

    state_.carry = sum > 0xFF;
    state_.overflow = (~(a ^ val) & (a ^ sum) & 0x80) != 0;
    state_.a = static_cast<std::uint8_t>(sum);
    update_nz_flags(state_.a);
}

void Interpreter::op_sbc(std::uint8_t val) {
    // A - val - borrow is the same as adding the inverse
    op_adc(static_cast<std::uint8_t>(val ^ 0xFF));
}

std::uint16_t Interpreter::resolve_address(AddressingMode mode) {
    const std::uint16_t operand = pc_;

    switch (mode) {
        case AddressingMode::Implied:
        case AddressingMode::Accumulator:
            return 0;
        case AddressingMode::Immediate:
            pc_ += 1;
            return operand;
        case AddressingMode::ZeroPage:
            pc_ += 1;
            return memory_[operand];
        case AddressingMode::ZeroPageX:
            pc_ += 1;
            return static_cast<std::uint8_t>(memory_[operand] + state_.x);
        case AddressingMode::ZeroPageY:
            pc_ += 1;
            return static_cast<std::uint8_t>(memory_[operand] + state_.y);
        case AddressingMode::Relative:
            pc_ += 1;
            return static_cast<std::uint16_t>(pc_ + static_cast<std::int8_t>(memory_[operand]));
        case AddressingMode::Absolute:
            pc_ += 2;
            return read16(operand);
        case AddressingMode::AbsoluteX:
            pc_ += 2;
            return static_cast<std::uint16_t>(read16(operand) + state_.x);
        case AddressingMode::AbsoluteY:
            pc_ += 2;
            return static_cast<std::uint16_t>(read16(operand) + state_.y);
        case AddressingMode::Indirect: {
            pc_ += 2;
            // the high byte never leaves the page, JMP ($10FF) reads $10FF and $1000
            const std::uint16_t ptr = read16(operand);
            const std::uint16_t high_address = (ptr & 0xFF00) | static_cast<std::uint8_t>(ptr + 1);
            return static_cast<std::uint16_t>(memory_[ptr] | (memory_[high_address] << 8));
        }
        case AddressingMode::IndexedIndirect:
            pc_ += 1;
            return read16_zero_page(static_cast<std::uint8_t>(memory_[operand] + state_.x));
        case AddressingMode::IndirectIndexed:
            pc_ += 1;
            return static_cast<std::uint16_t>(read16_zero_page(memory_[operand]) + state_.y);
    }

    return 0;
}

std::uint32_t Interpreter::step() {
    const std::uint16_t start = pc_;
    const Opcode& opcode = opcode_table[memory_[pc_]];

    if (opcode.operation == Operation::Invalid) {
        return Stop::unresolved | start;
    }

    ++pc_;
    const std::uint16_t address = resolve_address(opcode.mode);
    const std::uint32_t stop = execute(opcode.operation, opcode.mode, address);

    if (stop != 0) {
        return stop | start;
    }

    return 0;
}

std::uint32_t Interpreter::run(std::uint64_t max_steps) {
    for (std::uint64_t i = 0; i < max_steps; ++i) {
        const std::uint32_t stop = step();

        if (stop != 0) {
            return stop;
        }
    }

    return Stop::step_limit | pc_;
}

std::uint32_t Interpreter::execute(Operation operation, AddressingMode mode, std::uint16_t address) {
    // shifts are the only ones that work on either A or memory
    std::uint8_t& target = mode == AddressingMode::Accumulator ? state_.a : memory_[address];

    switch (operation) {
        case Operation::ADC:
            op_adc(memory_[address]);
            break;
        case Operation::AND:
            state_.a &= memory_[address];
            update_nz_flags(state_.a);
            break;
        case Operation::ASL:
            state_.carry = target >> 7;
            target = static_cast<std::uint8_t>(target << 1);
            update_nz_flags(target);
            break;
        case Operation::BIT: {
            const std::uint8_t val = memory_[address];
            state_.zero = (state_.a & val) == 0;
            state_.overflow = (val >> 6) & 1;
            state_.negative = val >> 7;
            break;
        }
        case Operation::CLC:
            state_.carry = 0;
            break;
        case Operation::CLD:
            state_.decimal = 0;
            break;
        case Operation::CLI:
            state_.interrupt = 0;
            break;
        case Operation::CLV:
            state_.overflow = 0;
            break;
        case Operation::CMP:
            compare_register(state_.a, memory_[address]);
            break;
        case Operation::CPX:
            compare_register(state_.x, memory_[address]);
            break;
        case Operation::CPY:
            compare_register(state_.y, memory_[address]);
            break;
        case Operation::DEC:
            update_nz_flags(--memory_[address]);
            break;
        case Operation::DEX:
            update_nz_flags(--state_.x);
            break;
        case Operation::DEY:
            update_nz_flags(--state_.y);
            break;
        case Operation::EOR:
            state_.a ^= memory_[address];
            update_nz_flags(state_.a);
            break;
        case Operation::INC:
            update_nz_flags(++memory_[address]);
            break;
        case Operation::INX:
            update_nz_flags(++state_.x);
            break;
        case Operation::INY:
            update_nz_flags(++state_.y);
            break;
        case Operation::LDA:
            state_.a = memory_[address];
            update_nz_flags(state_.a);
            break;
        case Operation::LDX:
            state_.x = memory_[address];
            update_nz_flags(state_.x);
            break;
        case Operation::LDY:
            state_.y = memory_[address];
            update_nz_flags(state_.y);
            break;
        case Operation::LSR:
            state_.carry = target & 1;
            target >>= 1;
            update_nz_flags(target);
            break;
        case Operation::NOP:
            break;
        case Operation::ORA:
            state_.a |= memory_[address];
            update_nz_flags(state_.a);
            break;
        case Operation::ROL: {
            const std::uint8_t old_carry = state_.carry;
            state_.carry = target >> 7;
            target = static_cast<std::uint8_t>((target << 1) | old_carry);
            update_nz_flags(target);
            break;
        }
        case Operation::ROR: {
            const std::uint8_t old_carry = state_.carry;
            state_.carry = target & 1;
            target = static_cast<std::uint8_t>((target >> 1) | (old_carry << 7));
            update_nz_flags(target);
            break;
        }
        case Operation::SBC:
            op_sbc(memory_[address]);
            break;
        case Operation::SEC:
            state_.carry = 1;
            break;
        case Operation::SED:
            state_.decimal = 1;
            break;
        case Operation::SEI:
            state_.interrupt = 1;
            break;
        case Operation::STA:
            memory_[address] = state_.a;
            break;
        case Operation::STX:
            memory_[address] = state_.x;
            break;
        case Operation::STY:
            memory_[address] = state_.y;
            break;
        case Operation::TAX:
            state_.x = state_.a;
            update_nz_flags(state_.x);
            break;
        case Operation::TAY:
            state_.y = state_.a;
            update_nz_flags(state_.y);
            break;
        case Operation::TSX:
            state_.x = state_.sp;
            update_nz_flags(state_.x);
            break;
        case Operation::TXA:
            state_.a = state_.x;
            update_nz_flags(state_.a);
            break;
        case Operation::TXS:
            state_.sp = state_.x;
            break;
        case Operation::TYA:
            state_.a = state_.y;
            update_nz_flags(state_.a);
            break;
        default:
            // not implemented yet
            return Stop::unresolved;
    }

    return 0;
}

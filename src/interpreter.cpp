#include "interpreter.hpp"

Interpreter::Interpreter(CPUState& state, Memory& memory, std::uint16_t pc) : state_(state), memory_(memory), pc_(pc) {}

std::uint16_t Interpreter::read16(std::uint16_t addr) const {
    return static_cast<std::uint16_t>(memory_[addr] | (memory_[static_cast<std::uint16_t>(addr + 1)] << 8));
}

std::uint16_t Interpreter::read16_zero_page(std::uint8_t addr) const {
    return static_cast<std::uint16_t>(memory_[addr] | (memory_[static_cast<std::uint8_t>(addr + 1)] << 8));
}

void Interpreter::push(std::uint8_t val) {
    memory_[0x0100 | state_.sp] = val;
    --state_.sp;
}

std::uint8_t Interpreter::pop() {
    ++state_.sp;
    return memory_[0x0100 | state_.sp];
}

std::uint16_t Interpreter::pop16() {
    const std::uint8_t low = pop();
    const std::uint8_t high = pop();

    return static_cast<std::uint16_t>(low | (high << 8));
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

    if (!state_.decimal) {
        state_.carry = sum > 0xFF;
        state_.overflow = (~(a ^ val) & (a ^ sum) & 0x80) != 0;
        state_.a = static_cast<std::uint8_t>(sum);
        update_nz_flags(state_.a);
        return;
    }

    // NMOS decimal mode: Z comes from the binary sum, N and V from halfway through the BCD fixup
    int low = (a & 0x0F) + (val & 0x0F) + state_.carry;
    if (low >= 0x0A) {
        low = ((low + 0x06) & 0x0F) + 0x10;
    }

    int result = (a & 0xF0) + (val & 0xF0) + low;
    state_.zero = (sum & 0xFF) == 0;
    state_.negative = (result & 0x80) != 0;
    state_.overflow = (~(a ^ val) & (a ^ result) & 0x80) != 0;

    if (result >= 0xA0) {
        result += 0x60;
    }

    state_.carry = result >= 0x100;
    state_.a = static_cast<std::uint8_t>(result);
}

void Interpreter::op_sbc(std::uint8_t val) {
    const std::uint8_t a = state_.a;
    const int borrow = 1 - state_.carry;
    const int diff = a - val - borrow;

    // all the flags come from the binary result, even in decimal mode
    state_.carry = diff >= 0;
    state_.overflow = ((a ^ val) & (a ^ diff) & 0x80) != 0;
    update_nz_flags(static_cast<std::uint8_t>(diff));

    if (!state_.decimal) {
        state_.a = static_cast<std::uint8_t>(diff);
        return;
    }

    int low = (a & 0x0F) - (val & 0x0F) - borrow;
    if (low < 0) {
        low = ((low - 0x06) & 0x0F) - 0x10;
    }

    int result = (a & 0xF0) - (val & 0xF0) + low;
    if (result < 0) {
        result -= 0x60;
    }

    state_.a = static_cast<std::uint8_t>(result);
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

    const bool is_jump = opcode.mode == AddressingMode::Relative || opcode.operation == Operation::JMP;
    if (is_jump && pc_ == start) {
        return Stop::trap | start;
    }

    return 0;
}

std::uint32_t Interpreter::run(std::uint64_t max_steps) {
    for (std::uint64_t i = 0; i < max_steps; ++i) {
        const Operation operation = opcode_table[memory_[pc_]].operation;
        const std::uint32_t stop = step();

        if (stop != 0) {
            return stop;
        }

        if ((operation == Operation::RTS || operation == Operation::RTI) && pc_ == Stop::return_address) {
            return Stop::return_address;
        }
    }

    return Stop::step_limit | pc_;
}

std::uint32_t Interpreter::execute(Operation operation, AddressingMode mode, std::uint16_t address) {
    // shifts are the only ones that work on either A or memory
    std::uint8_t& target = mode == AddressingMode::Accumulator ? state_.a : memory_[address];

    auto branch = [&](bool condition) {
        if (condition) {
            pc_ = address;
        }
    };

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
        case Operation::BCC:
            branch(!state_.carry);
            break;
        case Operation::BCS:
            branch(state_.carry);
            break;
        case Operation::BEQ:
            branch(state_.zero);
            break;
        case Operation::BIT: {
            const std::uint8_t val = memory_[address];
            state_.zero = (state_.a & val) == 0;
            state_.overflow = (val >> 6) & 1;
            state_.negative = val >> 7;
            break;
        }
        case Operation::BMI:
            branch(state_.negative);
            break;
        case Operation::BNE:
            branch(!state_.zero);
            break;
        case Operation::BPL:
            branch(!state_.negative);
            break;
        case Operation::BRK: {
            if (!brk_uses_vector_) {
                return Stop::brk;
            }

            // BRK has a padding byte after it
            const std::uint16_t return_address = static_cast<std::uint16_t>(pc_ + 1);
            push(static_cast<std::uint8_t>(return_address >> 8));
            push(static_cast<std::uint8_t>(return_address & 0xFF));
            push(state_.status() | StatusBit::brk);
            state_.interrupt = 1;
            pc_ = read16(0xFFFE);
            break;
        }
        case Operation::BVC:
            branch(!state_.overflow);
            break;
        case Operation::BVS:
            branch(state_.overflow);
            break;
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
        case Operation::JMP:
            pc_ = address;
            break;
        case Operation::JSR: {
            // pushes the address of its own last byte, RTS makes up for it
            const std::uint16_t return_address = static_cast<std::uint16_t>(pc_ - 1);
            push(static_cast<std::uint8_t>(return_address >> 8));
            push(static_cast<std::uint8_t>(return_address & 0xFF));
            pc_ = address;
            break;
        }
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
        case Operation::PHA:
            push(state_.a);
            break;
        case Operation::PHP:
            push(state_.status() | StatusBit::brk);
            break;
        case Operation::PLA:
            state_.a = pop();
            update_nz_flags(state_.a);
            break;
        case Operation::PLP:
            state_.set_status(pop());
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
        case Operation::RTI:
            state_.set_status(pop());
            pc_ = pop16();
            break;
        case Operation::RTS:
            pc_ = static_cast<std::uint16_t>(pop16() + 1);
            break;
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
        case Operation::Invalid:
            return Stop::unresolved;
    }

    return 0;
}

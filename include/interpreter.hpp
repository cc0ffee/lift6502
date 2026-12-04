#pragma once
#include "cpu_state.hpp"
#include "opcodes.hpp"
#include <cstdint>

// plain 6502 interpreter, it's what the lifted code gets compared against.
// no cycle counting, interrupts or dummy reads since the lifter doesn't have them either
class Interpreter {
public:
    Interpreter(CPUState& state, Memory& memory, std::uint16_t pc);

    // returns 0 to keep going, otherwise one of the Stop reasons | PC
    std::uint32_t step();
    std::uint32_t run(std::uint64_t max_steps);

    std::uint16_t pc() const { return pc_; }

    // go through the $FFFE vector on BRK like the real thing instead of stopping
    bool brk_uses_vector_{false};

private:
    std::uint16_t read16(std::uint16_t addr) const;
    std::uint16_t read16_zero_page(std::uint8_t addr) const;

    void push(std::uint8_t val);
    std::uint8_t pop();
    std::uint16_t pop16();

    void update_nz_flags(std::uint8_t val);
    void compare_register(std::uint8_t reg, std::uint8_t val);
    void op_adc(std::uint8_t val);
    void op_sbc(std::uint8_t val);

    // returns the address the instruction works on and moves the PC past the operand
    std::uint16_t resolve_address(AddressingMode mode);
    std::uint32_t execute(Operation operation, AddressingMode mode, std::uint16_t address);

    CPUState& state_;
    Memory& memory_;
    std::uint16_t pc_{0};
};

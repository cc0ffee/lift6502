#include "cpu_state.hpp"
#include <format>

std::uint8_t CPUState::status() const {
    return static_cast<std::uint8_t>(
        carry |
        (zero << 1) |
        (interrupt << 2) |
        (decimal << 3) |
        StatusBit::unused |
        (overflow << 6) |
        (negative << 7)
    );
}

void CPUState::set_status(std::uint8_t val) {
    carry = (val & StatusBit::carry) != 0;
    zero = (val & StatusBit::zero) != 0;
    interrupt = (val & StatusBit::interrupt) != 0;
    decimal = (val & StatusBit::decimal) != 0;
    overflow = (val & StatusBit::overflow) != 0;
    negative = (val & StatusBit::negative) != 0;
}

std::string CPUState::to_string() const {
    return std::format("A={:02X} X={:02X} Y={:02X} SP={:02X} P={:02X}", a, x, y, sp, status());
}

void push_return_address(CPUState& state, Memory& memory) {
    // RTS adds 1 to what it pops
    const auto addr = static_cast<std::uint16_t>(Stop::return_address - 1);

    memory[0x0100 | state.sp--] = static_cast<std::uint8_t>(addr >> 8);
    memory[0x0100 | state.sp--] = static_cast<std::uint8_t>(addr & 0xFF);
}

std::string describe_stop(std::uint32_t stop) {
    const std::uint32_t pc = stop & 0xFFFF;

    switch (stop & ~0xFFFFU) {
        case Stop::brk:
            return std::format("BRK at ${:04X}", pc);
        case Stop::unresolved:
            return std::format("unresolved PC ${:04X}", pc);
        case Stop::trap:
            return std::format("trapped in a loop at ${:04X}", pc);
        case Stop::step_limit:
            return std::format("step limit reached at ${:04X}", pc);
        default:
            return "returned";
    }
}

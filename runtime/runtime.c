// turns a lifted module into a normal executable:
//   lift6502 prog.bin -O -o prog.ll
//   clang -O2 prog.ll runtime/runtime.c -o prog
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// same layout as CPUState in include/cpu_state.hpp
struct cpu_state {
    uint8_t a, x, y, sp;
    uint8_t carry, zero, interrupt, decimal, overflow, negative;
};

// these come from the lifted module
extern uint32_t lift6502_run(struct cpu_state *cpu, uint8_t *mem, uint16_t pc);
extern const uint8_t lift6502_image[];
extern const uint32_t lift6502_size;
extern const uint16_t lift6502_base;
extern const uint16_t lift6502_entry;

static uint8_t memory[0x10000];

static void print_memory(int start, int rows) {
    for (int row = 0; row < rows; row++) {
        printf("$%04X:", start + row * 16);
        for (int i = 0; i < 16; i++) {
            printf(" %02X", memory[start + row * 16 + i]);
        }
        printf("\n");
    }
}

int main(void) {
    struct cpu_state cpu = { .sp = 0xFD, .interrupt = 1 };
    memcpy(memory + lift6502_base, lift6502_image, lift6502_size);

    // return address for the entry point, RTS adds 1 so this comes out as 0
    memory[0x100 | cpu.sp--] = 0xFF;
    memory[0x100 | cpu.sp--] = 0xFF;

    // anything that fits in 16 bits is a PC to continue from, see cpu_state.hpp
    uint32_t result = lift6502_entry;
    do {
        result = lift6502_run(&cpu, memory, (uint16_t)result);
    } while (result != 0 && result <= 0xFFFF);

    switch (result >> 16) {
        case 0: printf("returned\n"); break;
        case 1: printf("BRK at $%04X\n", result & 0xFFFF); break;
        case 2: printf("unresolved PC $%04X\n", result & 0xFFFF); break;
        case 3: printf("trapped in a loop at $%04X\n", result & 0xFFFF); break;
    }

    int status = cpu.carry | cpu.zero << 1 | cpu.interrupt << 2 | cpu.decimal << 3 | 0x20 | cpu.overflow << 6 | cpu.negative << 7;
    printf("A=%02X X=%02X Y=%02X SP=%02X P=%02X\n", cpu.a, cpu.x, cpu.y, cpu.sp, status);
    print_memory(0x0000, 4);
    print_memory(0x0200, 1);

    return (result >> 16) == 2;
}

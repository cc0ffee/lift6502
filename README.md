# lift6502

A simple 6502 to LLVM IR lifter written in C++20.

Give it a raw 6502 binary and it finds the code, turns every subroutine into an LLVM function, and from there the IR can be read, optimized, JIT compiled or built into a native executable.

All 151 official opcodes are supported, including decimal mode.

## Requirements

- A C++20-compatible compiler (with `<format>`, so GCC 13+ or Clang 17+)
- [CMake](https://cmake.org/) 3.16 or newer
- [LLVM](https://llvm.org/) development libraries (developed with LLVM 18)
- clang, only for building native executables

### Installing dependencies

Ubuntu/Debian (or WSL):

```bash
sudo apt update
sudo apt install build-essential cmake llvm-18-dev clang-18 libzstd-dev zlib1g-dev
```

### Build

```bash
cmake -S . -B build
cmake --build build
```

> NOTE: If CMake can't find LLVM, point it there with `-DLLVM_DIR=/usr/lib/llvm-18/cmake`

## Usage

```bash
./build/lift6502 program.bin --cfg        # functions and basic blocks
./build/lift6502 program.bin              # LLVM IR
./build/lift6502 program.bin -O           # optimized LLVM IR
./build/lift6502 program.bin --run        # JIT compile and run it
./build/lift6502 program.bin --interp     # same thing in the interpreter, to compare
```

Binaries are loaded at `$8000` unless `--base` says otherwise. `--no-decimal` makes ADC/SBC ignore the decimal flag like the NES does, which gets rid of a lot of IR.

To build a native executable:

```bash
./build/lift6502 program.bin -O -o program.ll
clang-18 -O2 program.ll runtime/runtime.c -o program
./program
```

## How it works

1. **Decode** (`instruction.cpp`): bytes to instructions, using the table in `opcodes.hpp`.
2. **Control flow** (`cfg.cpp`): follows every path from the entry point. JSR targets become functions and the rest gets split into basic blocks.
3. **Lift** (`lifter.cpp`): one LLVM block per 6502 block. Registers and flags live in a struct and memory is a 64KB array.
4. **Optimize** (`optimizer.cpp`): LLVM's `-O2`, which removes most of the flag updates nothing reads.

### Calls and returns

The 6502 stack is real memory that programs like to mess with, so JSR still pushes the return address and RTS still pops it. Every lifted function returns the PC it popped:

```llvm
%pc = call i32 @sub_8008(ptr %cpu, ptr %mem)
%10 = icmp eq i32 %pc, 32771
br i1 %10, label %block_8003, label %unwind_8000
```

If that isn't the address after the JSR, it's passed up to the next caller. That's enough for tricks like dropping a return address with PLA PLA. Values above `0xFFFF` mean the program stopped, see `cpu_state.hpp`.

### Limitations

- **Indirect jumps**: `JMP ($xxxx)` and RTS used as a jump only work if the target got lifted. When it isn't, the program stops with `unresolved PC $XXXX` and that address can be added with `--entry`.
- **Self modifying code** isn't supported. Stores to a fixed address inside of lifted code give a warning.
- **BRK** stops the program instead of going through the `$FFFE` vector.
- No unofficial opcodes, interrupts, cycle counting or memory mapped I/O.

### Acknowledgments
- [NESDev Wiki CPU Reference](https://www.nesdev.org/wiki/CPU)
- [6502.org Decimal Mode Tutorial](http://www.6502.org/tutorials/decimal_mode.html)
- [LLVM Language Reference](https://llvm.org/docs/LangRef.html)

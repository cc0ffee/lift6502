#include "cfg.hpp"
#include "cpu_state.hpp"
#include "image.hpp"
#include "instruction.hpp"
#include "interpreter.hpp"
#include "jit.hpp"
#include "lifter.hpp"
#include "optimizer.hpp"
#include <algorithm>
#include <cstdint>
#include <exception>
#include <format>
#include <iostream>
#include <llvm/IR/LLVMContext.h>
#include <llvm/Support/FileSystem.h>
#include <llvm/Support/raw_ostream.h>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

enum class Mode {
    Lift,
    Cfg,
    Disassemble,
    Interpret,
    Run
};

constexpr std::uint64_t MAX_STEPS = 100'000'000;

struct Options {
    Mode mode = Mode::Lift;
    std::string input;
    std::string output = "-";
    std::uint16_t base = 0x8000;
    std::vector<std::uint16_t> entries;
    bool optimize = false;
    bool decimal_mode = true;
};

static void print_usage() {
    std::cerr << "Usage: lift6502 [binary] [options]\n"
              << "Lifts a 6502 binary to LLVM IR.\n\n"
              << "  -o FILE        where to write the IR (default is stdout)\n"
              << "  -O             run LLVM's optimization passes on the result\n"
              << "  --no-decimal   ADC and SBC ignore the decimal flag, for the NES\n"
              << "  --base ADDR    address the binary is loaded at (default 0x8000)\n"
              << "  --entry ADDR   address to start from, can be repeated to add indirect jump targets\n"
              << "                 (default is the reset vector, or the base if there isn't one)\n"
              << "  --cfg          print functions and basic blocks\n"
              << "  --disasm       print a linear disassembly\n"
              << "  --interp       run it in the interpreter and print the final state\n"
              << "  --run          same but with the lifted code, JIT compiled\n";
}

static std::uint16_t parse_address(std::string text) {
    // 0x8000 and $8000 are both fine
    if (text.starts_with("$")) {
        text = "0x" + text.substr(1);
    }

    std::size_t used = 0;
    unsigned long value = 0;

    try {
        value = std::stoul(text, &used, 0);
    } catch (const std::exception&) {
        throw std::runtime_error("Bad address: " + text);
    }

    if (used != text.size() || value > 0xFFFF) {
        throw std::runtime_error("Bad address: " + text);
    }

    return static_cast<std::uint16_t>(value);
}

static void print_memory(const Memory& memory, std::uint16_t start, int rows) {
    for (int row = 0; row < rows; ++row) {
        std::string line = std::format("${:04X}:", start + row * 16);
        for (int i = 0; i < 16; ++i) {
            line += std::format(" {:02X}", memory[start + row * 16 + i]);
        }
        std::cout << line << '\n';
    }
}

// sets up memory, lets execute run the program and prints what's left
template <typename Execute> static void run(const Image& image, Execute execute) {
    CPUState state;
    auto memory = std::make_unique<Memory>();
    std::ranges::copy(image.data(), memory->begin() + image.base());
    push_return_address(state, *memory);

    const std::uint32_t stop = execute(state, *memory);

    std::cout << describe_stop(stop) << '\n' << state.to_string() << '\n';
    print_memory(*memory, 0x0000, 4);
    print_memory(*memory, 0x0200, 1);
}

static Options parse_options(int argc, char* argv[]) {
    Options options;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];

        auto next_arg = [&] {
            if (i + 1 >= argc) {
                throw std::runtime_error("Missing value for " + arg);
            }
            return std::string(argv[++i]);
        };

        if (arg == "-o") {
            options.output = next_arg();
        } else if (arg == "-O") {
            options.optimize = true;
        } else if (arg == "--no-decimal") {
            options.decimal_mode = false;
        } else if (arg == "--base") {
            options.base = parse_address(next_arg());
        } else if (arg == "--entry") {
            options.entries.push_back(parse_address(next_arg()));
        } else if (arg == "--cfg") {
            options.mode = Mode::Cfg;
        } else if (arg == "--disasm") {
            options.mode = Mode::Disassemble;
        } else if (arg == "--interp") {
            options.mode = Mode::Interpret;
        } else if (arg == "--run") {
            options.mode = Mode::Run;
        } else if (arg.starts_with("-") || !options.input.empty()) {
            throw std::runtime_error("Unknown argument: " + arg);
        } else {
            options.input = arg;
        }
    }

    return options;
}

static void write_module(const llvm::Module& module, const std::string& path) {
    std::error_code error;
    llvm::raw_fd_ostream out(path, error, llvm::sys::fs::OF_Text);

    if (error) {
        throw std::runtime_error("Failed to write " + path + ": " + error.message());
    }

    module.print(out, nullptr);
}

int main(int argc, char* argv[]) {
    try {
        Options options = parse_options(argc, argv);

        if (options.input.empty()) {
            print_usage();
            return 1;
        }

        const Image image = Image::from_file(options.input, options.base);

        if (options.entries.empty()) {
            options.entries.push_back(image.default_entry());
        }

        if (options.mode == Mode::Disassemble) {
            print_disassembly(std::cout, image);
            return 0;
        }

        if (options.mode == Mode::Interpret) {
            run(image, [&](CPUState& state, Memory& memory) {
                return Interpreter(state, memory, options.entries.front()).run(MAX_STEPS);
            });
            return 0;
        }

        const ControlFlow cfg(image, options.entries);

        if (options.mode == Mode::Cfg) {
            cfg.print(std::cout);
            return 0;
        }

        for (const Instruction& instruction : cfg.find_self_modifying()) {
            std::cerr << std::format("warning: ${:04X}: {} writes to lifted code, the change won't be seen\n",
                instruction.address, instruction.to_string());
        }

        auto context = std::make_unique<llvm::LLVMContext>();
        auto module = Lifter(*context, image, cfg, options.decimal_mode).lift();

        if (options.optimize) {
            optimize(*module);
        }

        if (options.mode == Mode::Run) {
            const JIT jit(std::move(context), std::move(module));
            run(image, [&](CPUState& state, Memory& memory) {
                return jit.run(state, memory, options.entries.front());
            });
            return 0;
        }

        write_module(*module, options.output);
    } catch (const std::exception& e) {
        std::cerr << "lift6502: " << e.what() << '\n';
        return 1;
    }

    return 0;
}

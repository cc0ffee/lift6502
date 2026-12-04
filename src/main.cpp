#include "cfg.hpp"
#include "cpu_state.hpp"
#include "image.hpp"
#include "instruction.hpp"
#include "interpreter.hpp"
#include <algorithm>
#include <cstdint>
#include <exception>
#include <format>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

enum class Mode {
    Cfg,
    Disassemble,
    Interpret
};

constexpr std::uint64_t MAX_STEPS = 100'000'000;

struct Options {
    Mode mode = Mode::Cfg;
    std::string input;
    std::uint16_t base = 0x8000;
    std::vector<std::uint16_t> entries;
};

static void print_usage() {
    std::cerr << "Usage: lift6502 [binary] [options]\n"
              << "  --base ADDR    address the binary is loaded at (default 0x8000)\n"
              << "  --entry ADDR   address to start from, can be repeated to add indirect jump targets\n"
              << "                 (default is the reset vector, or the base if there isn't one)\n"
              << "  --cfg          print functions and basic blocks\n"
              << "  --disasm       print a linear disassembly\n"
              << "  --interp       run it in the interpreter and print the final state\n";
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

static void run(const Image& image, std::uint16_t entry) {
    CPUState state;
    auto memory = std::make_unique<Memory>();
    std::ranges::copy(image.data(), memory->begin() + image.base());
    push_return_address(state, *memory);

    Interpreter interpreter(state, *memory, entry);
    const std::uint32_t stop = interpreter.run(MAX_STEPS);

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

        if (arg == "--base") {
            options.base = parse_address(next_arg());
        } else if (arg == "--entry") {
            options.entries.push_back(parse_address(next_arg()));
        } else if (arg == "--cfg") {
            options.mode = Mode::Cfg;
        } else if (arg == "--disasm") {
            options.mode = Mode::Disassemble;
        } else if (arg == "--interp") {
            options.mode = Mode::Interpret;
        } else if (arg.starts_with("-") || !options.input.empty()) {
            throw std::runtime_error("Unknown argument: " + arg);
        } else {
            options.input = arg;
        }
    }

    return options;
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
            run(image, options.entries.front());
            return 0;
        }

        const ControlFlow cfg(image, options.entries);
        cfg.print(std::cout);
    } catch (const std::exception& e) {
        std::cerr << "lift6502: " << e.what() << '\n';
        return 1;
    }

    return 0;
}

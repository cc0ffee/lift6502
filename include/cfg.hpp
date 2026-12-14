#pragma once
#include "image.hpp"
#include "instruction.hpp"
#include <cstdint>
#include <iosfwd>
#include <map>
#include <set>
#include <vector>

struct BasicBlock {
    std::uint16_t start = 0;
    // empty when the code here can't be decoded (data, unofficial opcode, outside of the image)
    std::vector<Instruction> instructions{};
    std::vector<std::uint16_t> successors{};
};

// everything reachable from entry without going into a JSR
struct Function {
    std::uint16_t entry = 0;
    std::map<std::uint16_t, BasicBlock> blocks{};
    std::set<std::uint16_t> calls{};
};

class ControlFlow {
public:
    // the first entry is where the program starts
    ControlFlow(const Image& image, const std::vector<std::uint16_t>& entries);

    const std::map<std::uint16_t, Function>& functions() const { return functions_; }

    std::uint16_t entry() const { return entry_; }

    // instructions that store to an address we lifted as code. Only catches fixed addresses,
    // there's no telling where indexed and indirect stores go
    std::vector<Instruction> find_self_modifying() const;

    void print(std::ostream& out) const;

private:
    Function explore(std::uint16_t entry) const;

    const Image& image_;
    std::uint16_t entry_{0};
    std::map<std::uint16_t, Function> functions_{};
};

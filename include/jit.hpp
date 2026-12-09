#pragma once
#include "cpu_state.hpp"
#include <cstdint>
#include <llvm/ExecutionEngine/Orc/LLJIT.h>
#include <llvm/IR/Module.h>
#include <memory>

// compiles a lifted module in memory and runs it
class JIT {
public:
    JIT(std::unique_ptr<llvm::LLVMContext> context, std::unique_ptr<llvm::Module> module);

    // returns Stop::return_address or a Stop reason | PC, same as the interpreter
    std::uint32_t run(CPUState& state, Memory& memory, std::uint16_t pc) const;
    // a single trip through the dispatch, gives back whatever PC the code returned with
    std::uint32_t call(CPUState& state, Memory& memory, std::uint16_t pc) const;

private:
    using RunFunction = std::uint32_t(CPUState*, std::uint8_t*, std::uint16_t);

    std::unique_ptr<llvm::orc::LLJIT> jit_;
    RunFunction* run_ = nullptr;
};

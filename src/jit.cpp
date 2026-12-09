#include "jit.hpp"
#include <llvm/Support/TargetSelect.h>
#include <stdexcept>
#include <utility>

static void check(llvm::Error error) {
    if (error) {
        throw std::runtime_error("JIT: " + llvm::toString(std::move(error)));
    }
}

template <typename T> static T check(llvm::Expected<T> result) {
    check(result.takeError());
    return std::move(*result);
}

JIT::JIT(std::unique_ptr<llvm::LLVMContext> context, std::unique_ptr<llvm::Module> module) {
    llvm::InitializeNativeTarget();
    llvm::InitializeNativeTargetAsmPrinter();

    jit_ = check(llvm::orc::LLJITBuilder().create());
    module->setDataLayout(jit_->getDataLayout());
    check(jit_->addIRModule(llvm::orc::ThreadSafeModule(std::move(module), std::move(context))));

    run_ = check(jit_->lookup("lift6502_run")).toPtr<RunFunction>();
}

std::uint32_t JIT::call(CPUState& state, Memory& memory, std::uint16_t pc) const {
    return run_(&state, memory.data(), pc);
}

std::uint32_t JIT::run(CPUState& state, Memory& memory, std::uint16_t pc) const {
    std::uint32_t result = pc;

    // a plain PC means something returned to an address no caller was waiting for, like pushing
    // an address and using RTS as a jump. That's fine as long as the address is lifted
    do {
        result = call(state, memory, static_cast<std::uint16_t>(result));
    } while (result != Stop::return_address && result <= 0xFFFF);

    return result;
}

#pragma once
#include "cfg.hpp"
#include "image.hpp"
#include "instruction.hpp"
#include <cstdint>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <map>
#include <memory>

// every 6502 subroutine becomes
//   i32 @sub_XXXX(ptr %cpu, ptr %mem)
// where %cpu is a CPUState, %mem is the 64KB address space and the result is either
// the PC that RTS/RTI popped or one of the Stop reasons (cpu_state.hpp)
class Lifter {
public:
    Lifter(llvm::LLVMContext& context, const Image& image, const ControlFlow& cfg);

    // can only be called once, the module is handed over
    std::unique_ptr<llvm::Module> lift();

private:
    // same order as CPUState
    enum Field : unsigned {
        A, X, Y, SP,
        Carry, Zero, Interrupt, Decimal, Overflow, Negative,
        FieldCount
    };

    void declare_functions();

    void lift_function(const Function& function);
    void lift_block(const BasicBlock& block);
    void lift_instruction(const Instruction& instruction);

    void begin_function(llvm::Function* function);
    llvm::BasicBlock* create_block(const llvm::Twine& name);

    void stop(std::uint32_t reason, std::uint16_t pc);

    llvm::LLVMContext& context_;
    const ControlFlow& cfg_;
    const Image& image_;
    std::unique_ptr<llvm::Module> module_;
    llvm::IRBuilder<> builder_;

    llvm::StructType* cpu_type_ = nullptr;
    std::map<std::uint16_t, llvm::Function*> subs_{};

    // for the function being lifted right now
    llvm::Function* function_ = nullptr;
    llvm::Value* cpu_ = nullptr;
    llvm::Value* mem_ = nullptr;
    std::map<std::uint16_t, llvm::BasicBlock*> blocks_{};
};

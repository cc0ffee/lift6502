#pragma once
#include "cfg.hpp"
#include "image.hpp"
#include "instruction.hpp"
#include <array>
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
    // without decimal mode SED does nothing to ADC and SBC, like on the NES
    Lifter(llvm::LLVMContext& context, const Image& image, const ControlFlow& cfg, bool decimal_mode = true);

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
    void create_dispatch();
    void create_image();
    void create_adc();
    void create_sbc();

    void lift_function(const Function& function);
    void lift_block(const BasicBlock& block);
    void lift_instruction(const Instruction& instruction);
    void lift_jsr(const Instruction& instruction);

    void begin_function(llvm::Function* function);
    llvm::BasicBlock* create_block(const llvm::Twine& name);

    llvm::Value* load(Field field);
    void store(Field field, llvm::Value* val);
    // flags are kept as i8 0/1, these go from and to i1
    llvm::Value* load_flag(Field flag);
    void store_flag(Field flag, llvm::Value* condition);
    void update_nz_flags(llvm::Value* val);

    llvm::Value* read_memory(llvm::Value* addr);
    void write_memory(llvm::Value* addr, llvm::Value* val);
    llvm::Value* read16_zero_page(llvm::Value* addr);
    llvm::Value* make16(llvm::Value* low, llvm::Value* high);

    void push(llvm::Value* val);
    llvm::Value* pop();
    llvm::Value* pop16();

    llvm::Value* resolve_address(const Instruction& instruction);
    llvm::Value* read_operand(const Instruction& instruction);

    void compare_register(Field reg, llvm::Value* val);
    void load_register(Field reg, llvm::Value* val);
    void branch(const Instruction& instruction, llvm::Value* condition);
    // for ASL, INC etc. where the same place gets read and written back
    template <typename Op> void read_modify_write(const Instruction& instruction, Op op);

    llvm::Value* status();
    void set_status(llvm::Value* val);

    void stop(std::uint32_t reason, std::uint16_t pc);

    llvm::LLVMContext& context_;
    const ControlFlow& cfg_;
    const Image& image_;
    bool decimal_mode_ = true;
    std::unique_ptr<llvm::Module> module_;
    llvm::IRBuilder<> builder_;

    llvm::StructType* cpu_type_ = nullptr;
    std::map<std::uint16_t, llvm::Function*> subs_{};
    llvm::Function* dispatch_ = nullptr;
    llvm::Function* adc_ = nullptr;
    llvm::Function* sbc_ = nullptr;

    // for the function being lifted right now
    llvm::Function* function_ = nullptr;
    llvm::Value* cpu_ = nullptr;
    llvm::Value* mem_ = nullptr;
    std::array<llvm::Value*, FieldCount> fields_{};
    std::map<std::uint16_t, llvm::BasicBlock*> blocks_{};
};

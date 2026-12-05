#include "lifter.hpp"
#include "cpu_state.hpp"
#include <format>
#include <llvm/IR/Verifier.h>
#include <llvm/Support/raw_ostream.h>
#include <stdexcept>

Lifter::Lifter(llvm::LLVMContext& context, const Image& image, const ControlFlow& cfg)
    : context_(context), cfg_(cfg), image_(image), module_(std::make_unique<llvm::Module>("lift6502", context)), builder_(context) {
    static_assert(sizeof(CPUState) == FieldCount, "CPUState and Field are out of sync");

    const std::vector<llvm::Type*> fields(FieldCount, builder_.getInt8Ty());
    cpu_type_ = llvm::StructType::create(context_, fields, "cpu");
}

std::unique_ptr<llvm::Module> Lifter::lift() {
    declare_functions();

    for (const auto& [entry, function] : cfg_.functions()) {
        lift_function(function);
    }

    std::string error;
    llvm::raw_string_ostream stream(error);
    if (llvm::verifyModule(*module_, &stream)) {
        throw std::runtime_error("Lifted module is broken: " + stream.str());
    }

    return std::move(module_);
}

void Lifter::declare_functions() {
    llvm::Type* ptr = builder_.getPtrTy();
    auto* sub_type = llvm::FunctionType::get(builder_.getInt32Ty(), {ptr, ptr}, false);

    for (const auto& [entry, function] : cfg_.functions()) {
        auto* sub = llvm::Function::Create(sub_type, llvm::Function::InternalLinkage, std::format("sub_{:04X}", entry), *module_);
        subs_[entry] = sub;
    }

    // the cpu state and the address space never overlap. Telling LLVM is what lets it
    // keep registers out of memory around every store
    for (llvm::Function& function : *module_) {
        function.getArg(0)->setName("cpu");
        function.addParamAttr(0, llvm::Attribute::NoAlias);
        function.getArg(1)->setName("mem");
        function.addParamAttr(1, llvm::Attribute::NoAlias);
    }
}

void Lifter::begin_function(llvm::Function* function) {
    function_ = function;
    cpu_ = function->getArg(0);
    mem_ = function->getArg(1);
    blocks_.clear();

    builder_.SetInsertPoint(create_block("entry"));
}

llvm::BasicBlock* Lifter::create_block(const llvm::Twine& name) {
    return llvm::BasicBlock::Create(context_, name, function_);
}

void Lifter::lift_function(const Function& function) {
    begin_function(subs_.at(function.entry));

    // blocks jump forward, so all of them have to exist first
    for (const auto& [start, block] : function.blocks) {
        blocks_[start] = create_block(std::format("block_{:04X}", start));
    }

    // LLVM's entry block can't be jumped to but the 6502 one can
    builder_.CreateBr(blocks_.at(function.entry));

    for (const auto& [start, block] : function.blocks) {
        lift_block(block);
    }
}

void Lifter::lift_block(const BasicBlock& block) {
    builder_.SetInsertPoint(blocks_.at(block.start));

    if (block.instructions.empty()) {
        stop(Stop::unresolved, block.start);
        return;
    }

    for (const Instruction& instruction : block.instructions) {
        lift_instruction(instruction);
    }

    // cut short by a leader, so just fall into the next one
    if (!block.instructions.back().ends_block()) {
        builder_.CreateBr(blocks_.at(block.successors.front()));
    }
}

void Lifter::stop(std::uint32_t reason, std::uint16_t pc) {
    builder_.CreateRet(builder_.getInt32(reason | pc));
}

void Lifter::lift_instruction(const Instruction& instruction) {
    switch (instruction.opcode.operation) {
        case Operation::BRK:
            stop(Stop::brk, instruction.address);
            break;
        default:
            throw std::runtime_error("Not implemented: " + instruction.to_string());
    }
}

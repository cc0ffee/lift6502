#include "lifter.hpp"
#include "cpu_state.hpp"
#include <format>
#include <llvm/IR/Verifier.h>
#include <llvm/Support/raw_ostream.h>
#include <stdexcept>

static constexpr const char* FIELD_NAMES[] = {"a", "x", "y", "sp", "c", "z", "i", "d", "v", "n"};

Lifter::Lifter(llvm::LLVMContext& context, const Image& image, const ControlFlow& cfg, bool decimal_mode)
    : context_(context), cfg_(cfg), image_(image), decimal_mode_(decimal_mode), module_(std::make_unique<llvm::Module>("lift6502", context)), builder_(context) {
    static_assert(sizeof(CPUState) == FieldCount, "CPUState and Field are out of sync");

    const std::vector<llvm::Type*> fields(FieldCount, builder_.getInt8Ty());
    cpu_type_ = llvm::StructType::create(context_, fields, "CPUState");
}

std::unique_ptr<llvm::Module> Lifter::lift() {
    declare_functions();
    create_adc();
    create_sbc();

    for (const auto& [entry, function] : cfg_.functions()) {
        lift_function(function);
    }

    create_dispatch();
    create_image();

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
    auto* helper_type = llvm::FunctionType::get(builder_.getVoidTy(), {ptr, builder_.getInt8Ty()}, false);
    auto* dispatch_type = llvm::FunctionType::get(builder_.getInt32Ty(), {ptr, ptr, builder_.getInt16Ty()}, false);

    for (const auto& [entry, function] : cfg_.functions()) {
        auto* sub = llvm::Function::Create(sub_type, llvm::Function::InternalLinkage, std::format("sub_{:04X}", entry), *module_);
        subs_[entry] = sub;
    }

    adc_ = llvm::Function::Create(helper_type, llvm::Function::InternalLinkage, "adc", *module_);
    sbc_ = llvm::Function::Create(helper_type, llvm::Function::InternalLinkage, "sbc", *module_);
    dispatch_ = llvm::Function::Create(dispatch_type, llvm::Function::ExternalLinkage, "lift6502_run", *module_);
    dispatch_->getArg(2)->setName("pc");

    // the cpu state and the address space never overlap. Telling LLVM is what lets it
    // keep registers out of memory around every store
    for (llvm::Function& function : *module_) {
        function.getArg(0)->setName("cpu");
        function.addParamAttr(0, llvm::Attribute::NoAlias);

        if (function.getArg(1)->getType()->isPointerTy()) {
            function.getArg(1)->setName("mem");
            function.addParamAttr(1, llvm::Attribute::NoAlias);
        } else {
            function.getArg(1)->setName("val");
        }
    }
}

// the original bytes still have to be in memory for data, runtime.c copies them from here
void Lifter::create_image() {
    auto add = [&](const char* name, llvm::Constant* val) {
        new llvm::GlobalVariable(*module_, val->getType(), true, llvm::GlobalVariable::ExternalLinkage, val, name);
    };

    add("lift6502_image", llvm::ConstantDataArray::get(context_, image_.data()));
    add("lift6502_size", builder_.getInt32(static_cast<std::uint32_t>(image_.data().size())));
    add("lift6502_base", builder_.getInt16(image_.base()));
    add("lift6502_entry", builder_.getInt16(cfg_.entry()));
}

// jumps from a runtime PC to whatever was lifted for it
void Lifter::create_dispatch() {
    begin_function(dispatch_);
    llvm::Value* pc = dispatch_->getArg(2);

    llvm::BasicBlock* unresolved = create_block("unresolved");
    auto* table = builder_.CreateSwitch(pc, unresolved, static_cast<unsigned>(subs_.size()));

    for (const auto& [entry, sub] : subs_) {
        llvm::BasicBlock* block = create_block(std::format("call_{:04X}", entry));
        table->addCase(builder_.getInt16(entry), block);

        builder_.SetInsertPoint(block);
        llvm::CallInst* call = builder_.CreateCall(sub, {cpu_, mem_});
        call->setTailCallKind(llvm::CallInst::TCK_Tail);
        builder_.CreateRet(call);
    }

    builder_.SetInsertPoint(unresolved);
    builder_.CreateRet(builder_.CreateOr(builder_.CreateZExt(pc, builder_.getInt32Ty()), Stop::unresolved));
}

// see Interpreter::op_adc for what the decimal part is doing
void Lifter::create_adc() {
    begin_function(adc_);
    llvm::Type* i16 = builder_.getInt16Ty();
    llvm::BasicBlock* binary = create_block("binary");
    llvm::BasicBlock* bcd = decimal_mode_ ? create_block("bcd") : nullptr;

    llvm::Value* a = builder_.CreateZExt(load(A), i16);
    llvm::Value* val = builder_.CreateZExt(adc_->getArg(1), i16);
    llvm::Value* carry = builder_.CreateZExt(load(Carry), i16);
    llvm::Value* sum = builder_.CreateAdd(builder_.CreateAdd(a, val), carry, "sum");
    llvm::Value* same_sign = builder_.CreateNot(builder_.CreateXor(a, val));

    auto store_overflow = [&](llvm::Value* result) {
        llvm::Value* bits = builder_.CreateAnd(same_sign, builder_.CreateXor(a, result));
        store_flag(Overflow, builder_.CreateICmpNE(builder_.CreateAnd(bits, 0x80), builder_.getInt16(0)));
    };

    if (decimal_mode_) {
        builder_.CreateCondBr(load_flag(Decimal), bcd, binary);
    } else {
        builder_.CreateBr(binary);
    }

    builder_.SetInsertPoint(binary);
    store_flag(Carry, builder_.CreateICmpUGT(sum, builder_.getInt16(0xFF)));
    store_overflow(sum);
    load_register(A, builder_.CreateTrunc(sum, builder_.getInt8Ty()));
    builder_.CreateRetVoid();

    if (!decimal_mode_) {
        return;
    }

    builder_.SetInsertPoint(bcd);
    llvm::Value* low = builder_.CreateAdd(builder_.CreateAdd(builder_.CreateAnd(a, 0x0F), builder_.CreateAnd(val, 0x0F)), carry, "low");
    llvm::Value* low_fixed = builder_.CreateAdd(builder_.CreateAnd(builder_.CreateAdd(low, builder_.getInt16(0x06)), 0x0F), builder_.getInt16(0x10));
    low = builder_.CreateSelect(builder_.CreateICmpUGE(low, builder_.getInt16(0x0A)), low_fixed, low);

    llvm::Value* result = builder_.CreateAdd(builder_.CreateAdd(builder_.CreateAnd(a, 0xF0), builder_.CreateAnd(val, 0xF0)), low, "result");
    store_flag(Zero, builder_.CreateICmpEQ(builder_.CreateAnd(sum, 0xFF), builder_.getInt16(0)));
    store_flag(Negative, builder_.CreateICmpNE(builder_.CreateAnd(result, 0x80), builder_.getInt16(0)));
    store_overflow(result);

    llvm::Value* result_fixed = builder_.CreateAdd(result, builder_.getInt16(0x60));
    result = builder_.CreateSelect(builder_.CreateICmpUGE(result, builder_.getInt16(0xA0)), result_fixed, result);
    store_flag(Carry, builder_.CreateICmpUGE(result, builder_.getInt16(0x100)));
    store(A, builder_.CreateTrunc(result, builder_.getInt8Ty()));
    builder_.CreateRetVoid();
}

void Lifter::create_sbc() {
    begin_function(sbc_);
    llvm::Type* i16 = builder_.getInt16Ty();
    llvm::BasicBlock* binary = create_block("binary");
    llvm::BasicBlock* bcd = decimal_mode_ ? create_block("bcd") : nullptr;

    llvm::Value* a = builder_.CreateZExt(load(A), i16);
    llvm::Value* val = builder_.CreateZExt(sbc_->getArg(1), i16);
    llvm::Value* borrow = builder_.CreateSub(builder_.getInt16(1), builder_.CreateZExt(load(Carry), i16), "borrow");
    llvm::Value* diff = builder_.CreateSub(builder_.CreateSub(a, val), borrow, "diff");
    llvm::Value* diff8 = builder_.CreateTrunc(diff, builder_.getInt8Ty());
    llvm::Value* zero = builder_.getInt16(0);

    // all the flags come from the binary result, even in decimal mode
    llvm::Value* bits = builder_.CreateAnd(builder_.CreateXor(a, val), builder_.CreateXor(a, diff));
    store_flag(Carry, builder_.CreateICmpSGE(diff, zero));
    store_flag(Overflow, builder_.CreateICmpNE(builder_.CreateAnd(bits, 0x80), zero));
    update_nz_flags(diff8);

    if (decimal_mode_) {
        builder_.CreateCondBr(load_flag(Decimal), bcd, binary);
    } else {
        builder_.CreateBr(binary);
    }

    builder_.SetInsertPoint(binary);
    store(A, diff8);
    builder_.CreateRetVoid();

    if (!decimal_mode_) {
        return;
    }

    builder_.SetInsertPoint(bcd);
    llvm::Value* low = builder_.CreateSub(builder_.CreateSub(builder_.CreateAnd(a, 0x0F), builder_.CreateAnd(val, 0x0F)), borrow, "low");
    llvm::Value* low_fixed = builder_.CreateSub(builder_.CreateAnd(builder_.CreateSub(low, builder_.getInt16(0x06)), 0x0F), builder_.getInt16(0x10));
    low = builder_.CreateSelect(builder_.CreateICmpSLT(low, zero), low_fixed, low);

    llvm::Value* result = builder_.CreateAdd(builder_.CreateSub(builder_.CreateAnd(a, 0xF0), builder_.CreateAnd(val, 0xF0)), low, "result");
    llvm::Value* result_fixed = builder_.CreateSub(result, builder_.getInt16(0x60));
    result = builder_.CreateSelect(builder_.CreateICmpSLT(result, zero), result_fixed, result);
    store(A, builder_.CreateTrunc(result, builder_.getInt8Ty()));
    builder_.CreateRetVoid();
}

void Lifter::begin_function(llvm::Function* function) {
    function_ = function;
    cpu_ = function->getArg(0);
    mem_ = function->getArg(1);
    blocks_.clear();

    builder_.SetInsertPoint(create_block("entry"));

    // the dispatch only passes the pointers along
    if (function == dispatch_) {
        return;
    }

    for (unsigned i = 0; i < FieldCount; ++i) {
        fields_[i] = builder_.CreateStructGEP(cpu_type_, cpu_, i, std::string("p_") + FIELD_NAMES[i]);
    }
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

llvm::Value* Lifter::load(Field field) {
    return builder_.CreateLoad(builder_.getInt8Ty(), fields_[field], FIELD_NAMES[field]);
}

void Lifter::store(Field field, llvm::Value* val) {
    builder_.CreateStore(val, fields_[field]);
}

llvm::Value* Lifter::load_flag(Field flag) {
    return builder_.CreateICmpNE(load(flag), builder_.getInt8(0));
}

void Lifter::store_flag(Field flag, llvm::Value* condition) {
    store(flag, builder_.CreateZExt(condition, builder_.getInt8Ty()));
}

void Lifter::update_nz_flags(llvm::Value* val) {
    store_flag(Zero, builder_.CreateICmpEQ(val, builder_.getInt8(0)));
    store(Negative, builder_.CreateLShr(val, 7));
}

llvm::Value* Lifter::read_memory(llvm::Value* addr) {
    llvm::Value* index = builder_.CreateZExt(addr, builder_.getInt64Ty());
    return builder_.CreateLoad(builder_.getInt8Ty(), builder_.CreateInBoundsGEP(builder_.getInt8Ty(), mem_, index));
}

void Lifter::write_memory(llvm::Value* addr, llvm::Value* val) {
    llvm::Value* index = builder_.CreateZExt(addr, builder_.getInt64Ty());
    builder_.CreateStore(val, builder_.CreateInBoundsGEP(builder_.getInt8Ty(), mem_, index));
}

llvm::Value* Lifter::make16(llvm::Value* low, llvm::Value* high) {
    llvm::Type* i16 = builder_.getInt16Ty();
    return builder_.CreateOr(builder_.CreateZExt(low, i16), builder_.CreateShl(builder_.CreateZExt(high, i16), 8));
}

// addr is an i8 so the + 1 wraps around inside of the zero page
llvm::Value* Lifter::read16_zero_page(llvm::Value* addr) {
    llvm::Value* low = read_memory(addr);
    llvm::Value* high = read_memory(builder_.CreateAdd(addr, builder_.getInt8(1)));
    return make16(low, high);
}

void Lifter::push(llvm::Value* val) {
    llvm::Value* sp = load(SP);
    write_memory(make16(sp, builder_.getInt8(0x01)), val);
    store(SP, builder_.CreateSub(sp, builder_.getInt8(1)));
}

llvm::Value* Lifter::pop() {
    llvm::Value* sp = builder_.CreateAdd(load(SP), builder_.getInt8(1));
    store(SP, sp);
    return read_memory(make16(sp, builder_.getInt8(0x01)));
}

llvm::Value* Lifter::pop16() {
    llvm::Value* low = pop();
    llvm::Value* high = pop();
    return make16(low, high);
}

llvm::Value* Lifter::resolve_address(const Instruction& instruction) {
    llvm::Type* i16 = builder_.getInt16Ty();
    llvm::Value* operand8 = builder_.getInt8(static_cast<std::uint8_t>(instruction.operand));
    llvm::Value* operand16 = builder_.getInt16(instruction.operand);

    switch (instruction.opcode.mode) {
        case AddressingMode::ZeroPage:
        case AddressingMode::Absolute:
            return operand16;
        case AddressingMode::ZeroPageX:
            return builder_.CreateZExt(builder_.CreateAdd(operand8, load(X)), i16);
        case AddressingMode::ZeroPageY:
            return builder_.CreateZExt(builder_.CreateAdd(operand8, load(Y)), i16);
        case AddressingMode::AbsoluteX:
            return builder_.CreateAdd(operand16, builder_.CreateZExt(load(X), i16));
        case AddressingMode::AbsoluteY:
            return builder_.CreateAdd(operand16, builder_.CreateZExt(load(Y), i16));
        case AddressingMode::Indirect: {
            // JMP ($10FF) reads $10FF and $1000
            const std::uint16_t high_address = (instruction.operand & 0xFF00) | static_cast<std::uint8_t>(instruction.operand + 1);
            return make16(read_memory(operand16), read_memory(builder_.getInt16(high_address)));
        }
        case AddressingMode::IndexedIndirect:
            return read16_zero_page(builder_.CreateAdd(operand8, load(X)));
        case AddressingMode::IndirectIndexed:
            return builder_.CreateAdd(read16_zero_page(operand8), builder_.CreateZExt(load(Y), i16));
        default:
            break;
    }

    throw std::runtime_error("No address for " + instruction.to_string());
}

llvm::Value* Lifter::read_operand(const Instruction& instruction) {
    if (instruction.opcode.mode == AddressingMode::Immediate) {
        return builder_.getInt8(static_cast<std::uint8_t>(instruction.operand));
    }

    return read_memory(resolve_address(instruction));
}

void Lifter::load_register(Field reg, llvm::Value* val) {
    store(reg, val);
    update_nz_flags(val);
}

void Lifter::compare_register(Field reg, llvm::Value* val) {
    llvm::Value* current = load(reg);
    store_flag(Carry, builder_.CreateICmpUGE(current, val));
    update_nz_flags(builder_.CreateSub(current, val));
}

void Lifter::branch(const Instruction& instruction, llvm::Value* condition) {
    llvm::BasicBlock* taken = nullptr;

    if (instruction.target() == instruction.address) {
        taken = create_block(std::format("trap_{:04X}", instruction.address));
    } else {
        taken = blocks_.at(instruction.target());
    }

    builder_.CreateCondBr(condition, taken, blocks_.at(instruction.next()));

    if (instruction.target() == instruction.address) {
        builder_.SetInsertPoint(taken);
        stop(Stop::trap, instruction.address);
    }
}

template <typename Op> void Lifter::read_modify_write(const Instruction& instruction, Op op) {
    if (instruction.opcode.mode == AddressingMode::Accumulator) {
        load_register(A, op(load(A)));
        return;
    }

    llvm::Value* address = resolve_address(instruction);
    llvm::Value* result = op(read_memory(address));
    write_memory(address, result);
    update_nz_flags(result);
}

llvm::Value* Lifter::status() {
    llvm::Value* result = builder_.getInt8(StatusBit::unused);

    auto add = [&](Field flag, unsigned bit) {
        result = builder_.CreateOr(result, builder_.CreateShl(load(flag), bit));
    };

    add(Carry, 0);
    add(Zero, 1);
    add(Interrupt, 2);
    add(Decimal, 3);
    add(Overflow, 6);
    add(Negative, 7);
    return result;
}

void Lifter::set_status(llvm::Value* val) {
    auto extract = [&](Field flag, unsigned bit) {
        store(flag, builder_.CreateAnd(builder_.CreateLShr(val, bit), 1));
    };

    extract(Carry, 0);
    extract(Zero, 1);
    extract(Interrupt, 2);
    extract(Decimal, 3);
    extract(Overflow, 6);
    extract(Negative, 7);
}

void Lifter::lift_jsr(const Instruction& instruction) {
    // pushes the address of its own last byte, RTS makes up for it
    const auto return_address = static_cast<std::uint16_t>(instruction.next() - 1);
    push(builder_.getInt8(static_cast<std::uint8_t>(return_address >> 8)));
    push(builder_.getInt8(static_cast<std::uint8_t>(return_address & 0xFF)));

    const auto sub = subs_.find(instruction.target());

    if (sub == subs_.end()) {
        stop(Stop::unresolved, instruction.target());
        return;
    }

    // normally the callee comes back with the address right after the JSR. If it doesn't then it
    // messed with the stack (or stopped), so pass it up until someone is expecting that address
    llvm::Value* pc = builder_.CreateCall(sub->second, {cpu_, mem_}, "pc");
    llvm::BasicBlock* unwind = create_block(std::format("unwind_{:04X}", instruction.address));
    builder_.CreateCondBr(builder_.CreateICmpEQ(pc, builder_.getInt32(instruction.next())), blocks_.at(instruction.next()), unwind);

    builder_.SetInsertPoint(unwind);
    builder_.CreateRet(pc);
}

void Lifter::lift_instruction(const Instruction& instruction) {
    llvm::Type* i32 = builder_.getInt32Ty();

    auto load_not_flag = [&](Field flag) {
        return builder_.CreateNot(load_flag(flag));
    };

    auto add_to_register = [&](Field reg, int val) {
        load_register(reg, builder_.CreateAdd(load(reg), builder_.getInt8(static_cast<std::uint8_t>(val))));
    };

    switch (instruction.opcode.operation) {
        case Operation::ADC:
            builder_.CreateCall(adc_, {cpu_, read_operand(instruction)});
            break;
        case Operation::AND:
            load_register(A, builder_.CreateAnd(load(A), read_operand(instruction)));
            break;
        case Operation::ASL:
            read_modify_write(instruction, [&](llvm::Value* val) {
                store(Carry, builder_.CreateLShr(val, 7));
                return builder_.CreateShl(val, 1);
            });
            break;
        case Operation::BCC:
            branch(instruction, load_not_flag(Carry));
            break;
        case Operation::BCS:
            branch(instruction, load_flag(Carry));
            break;
        case Operation::BEQ:
            branch(instruction, load_flag(Zero));
            break;
        case Operation::BIT: {
            llvm::Value* val = read_operand(instruction);
            store_flag(Zero, builder_.CreateICmpEQ(builder_.CreateAnd(load(A), val), builder_.getInt8(0)));
            store(Overflow, builder_.CreateAnd(builder_.CreateLShr(val, 6), 1));
            store(Negative, builder_.CreateLShr(val, 7));
            break;
        }
        case Operation::BMI:
            branch(instruction, load_flag(Negative));
            break;
        case Operation::BNE:
            branch(instruction, load_not_flag(Zero));
            break;
        case Operation::BPL:
            branch(instruction, load_not_flag(Negative));
            break;
        case Operation::BRK:
            stop(Stop::brk, instruction.address);
            break;
        case Operation::BVC:
            branch(instruction, load_not_flag(Overflow));
            break;
        case Operation::BVS:
            branch(instruction, load_flag(Overflow));
            break;
        case Operation::CLC:
            store(Carry, builder_.getInt8(0));
            break;
        case Operation::CLD:
            store(Decimal, builder_.getInt8(0));
            break;
        case Operation::CLI:
            store(Interrupt, builder_.getInt8(0));
            break;
        case Operation::CLV:
            store(Overflow, builder_.getInt8(0));
            break;
        case Operation::CMP:
            compare_register(A, read_operand(instruction));
            break;
        case Operation::CPX:
            compare_register(X, read_operand(instruction));
            break;
        case Operation::CPY:
            compare_register(Y, read_operand(instruction));
            break;
        case Operation::DEC:
            read_modify_write(instruction, [&](llvm::Value* val) {
                return builder_.CreateSub(val, builder_.getInt8(1));
            });
            break;
        case Operation::DEX:
            add_to_register(X, -1);
            break;
        case Operation::DEY:
            add_to_register(Y, -1);
            break;
        case Operation::EOR:
            load_register(A, builder_.CreateXor(load(A), read_operand(instruction)));
            break;
        case Operation::INC:
            read_modify_write(instruction, [&](llvm::Value* val) {
                return builder_.CreateAdd(val, builder_.getInt8(1));
            });
            break;
        case Operation::INX:
            add_to_register(X, 1);
            break;
        case Operation::INY:
            add_to_register(Y, 1);
            break;
        case Operation::JMP:
            if (instruction.opcode.mode == AddressingMode::Indirect) {
                // whatever it lands on will RTS for us, so its PC is ours too
                llvm::CallInst* call = builder_.CreateCall(dispatch_, {cpu_, mem_, resolve_address(instruction)}, "pc");
                call->setTailCallKind(llvm::CallInst::TCK_Tail);
                builder_.CreateRet(call);
            } else if (instruction.target() == instruction.address) {
                stop(Stop::trap, instruction.address);
            } else {
                builder_.CreateBr(blocks_.at(instruction.target()));
            }
            break;
        case Operation::JSR:
            lift_jsr(instruction);
            break;
        case Operation::LDA:
            load_register(A, read_operand(instruction));
            break;
        case Operation::LDX:
            load_register(X, read_operand(instruction));
            break;
        case Operation::LDY:
            load_register(Y, read_operand(instruction));
            break;
        case Operation::LSR:
            read_modify_write(instruction, [&](llvm::Value* val) {
                store(Carry, builder_.CreateAnd(val, 1));
                return builder_.CreateLShr(val, 1);
            });
            break;
        case Operation::NOP:
            break;
        case Operation::ORA:
            load_register(A, builder_.CreateOr(load(A), read_operand(instruction)));
            break;
        case Operation::PHA:
            push(load(A));
            break;
        case Operation::PHP:
            push(builder_.CreateOr(status(), StatusBit::brk));
            break;
        case Operation::PLA:
            load_register(A, pop());
            break;
        case Operation::PLP:
            set_status(pop());
            break;
        case Operation::ROL:
            read_modify_write(instruction, [&](llvm::Value* val) {
                llvm::Value* old_carry = load(Carry);
                store(Carry, builder_.CreateLShr(val, 7));
                return builder_.CreateOr(builder_.CreateShl(val, 1), old_carry);
            });
            break;
        case Operation::ROR:
            read_modify_write(instruction, [&](llvm::Value* val) {
                llvm::Value* old_carry = load(Carry);
                store(Carry, builder_.CreateAnd(val, 1));
                return builder_.CreateOr(builder_.CreateLShr(val, 1), builder_.CreateShl(old_carry, 7));
            });
            break;
        case Operation::RTI:
            set_status(pop());
            builder_.CreateRet(builder_.CreateZExt(pop16(), i32));
            break;
        case Operation::RTS:
            builder_.CreateRet(builder_.CreateZExt(builder_.CreateAdd(pop16(), builder_.getInt16(1)), i32));
            break;
        case Operation::SBC:
            builder_.CreateCall(sbc_, {cpu_, read_operand(instruction)});
            break;
        case Operation::SEC:
            store(Carry, builder_.getInt8(1));
            break;
        case Operation::SED:
            store(Decimal, builder_.getInt8(1));
            break;
        case Operation::SEI:
            store(Interrupt, builder_.getInt8(1));
            break;
        case Operation::STA:
            write_memory(resolve_address(instruction), load(A));
            break;
        case Operation::STX:
            write_memory(resolve_address(instruction), load(X));
            break;
        case Operation::STY:
            write_memory(resolve_address(instruction), load(Y));
            break;
        case Operation::TAX:
            load_register(X, load(A));
            break;
        case Operation::TAY:
            load_register(Y, load(A));
            break;
        case Operation::TSX:
            load_register(X, load(SP));
            break;
        case Operation::TXA:
            load_register(A, load(X));
            break;
        case Operation::TXS:
            store(SP, load(X));
            break;
        case Operation::TYA:
            load_register(A, load(Y));
            break;
        case Operation::Invalid:
            stop(Stop::unresolved, instruction.address);
            break;
    }
}

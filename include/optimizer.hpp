#pragma once
#include <llvm/IR/Module.h>

// LLVM's -O2 without unrolling and vectorizing, those only make the IR harder to follow
void optimize(llvm::Module& module);

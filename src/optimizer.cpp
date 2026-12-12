#include "optimizer.hpp"
#include <llvm/Passes/PassBuilder.h>

void optimize(llvm::Module& module) {
    llvm::PipelineTuningOptions options;
    options.LoopUnrolling = false;
    options.LoopVectorization = false;
    options.SLPVectorization = false;

    llvm::LoopAnalysisManager loop_analysis;
    llvm::FunctionAnalysisManager function_analysis;
    llvm::CGSCCAnalysisManager cgscc_analysis;
    llvm::ModuleAnalysisManager module_analysis;

    llvm::PassBuilder builder(nullptr, options);
    builder.registerModuleAnalyses(module_analysis);
    builder.registerCGSCCAnalyses(cgscc_analysis);
    builder.registerFunctionAnalyses(function_analysis);
    builder.registerLoopAnalyses(loop_analysis);
    builder.crossRegisterProxies(loop_analysis, function_analysis, cgscc_analysis, module_analysis);

    builder.buildPerModuleDefaultPipeline(llvm::OptimizationLevel::O2).run(module, module_analysis);
}

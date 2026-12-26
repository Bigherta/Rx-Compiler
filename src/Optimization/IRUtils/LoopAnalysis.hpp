#pragma once
#include "DominatorTreeBuilder.hpp"
#include "IRGenerator.hpp"

struct Loop {
    BasicBlock *header = nullptr;
    BasicBlock *preheader = nullptr;
    std::vector<BasicBlock *> latches;
    std::unordered_set<BasicBlock *> blocks;
};

class LoopAnalysis {
public:
    std::vector<Loop> loops;
    explicit LoopAnalysis(const DominatorTreeBuilder &domTree);
};
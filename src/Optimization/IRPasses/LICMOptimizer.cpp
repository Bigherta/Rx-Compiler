#include "LICMOptimizer.hpp"

LICMOptimizer::LICMOptimizer(FunctionModule &function,
                             const DominatorTreeBuilder &domTree,
                             const LoopAnalysis &loopAnalysis,
                             DefCollector &collector)
    : function(function), domTree(domTree), loopAnalysis(loopAnalysis),
      collector(collector) {}

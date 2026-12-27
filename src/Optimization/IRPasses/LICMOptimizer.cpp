#include "LICMOptimizer.hpp"
#include "AliasAnalysis.hpp"

LICMOptimizer::LICMOptimizer(FunctionModule &function,
                             const DominatorTreeBuilder &domTree,
                             const LoopAnalysis &loopAnalysis,
                             DefCollector &collector)
    : function(function), domTree(domTree), loopAnalysis(loopAnalysis),
      collector(collector), alias(collector) {}

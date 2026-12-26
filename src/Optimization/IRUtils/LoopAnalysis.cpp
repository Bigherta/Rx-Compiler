#include "LoopAnalysis.hpp"
#include "IRGenerator.hpp"
#include <deque>
#include <ranges>
#include <vector>

LoopAnalysis::LoopAnalysis(const DominatorTreeBuilder &domTree) {
  for (auto &block : std::views::reverse(domTree.reversePostOrder)) {
    auto header = block;
    BasicBlock *preheader = nullptr;
    std::vector<BasicBlock *> latches;
    latches.reserve(block->predecessors.size());
    for (auto &predecessor : block->predecessors) {
      if (domTree.dominates(block, predecessor)) {
        latches.emplace_back(predecessor);
      } else {
        preheader = predecessor;
      }
    }
    if (!latches.empty()) {
      loops.emplace_back(header, preheader, std::move(latches));
    }
  }
  for (auto &loop : loops) {
    loop.blocks.emplace(loop.header);
    std::deque<BasicBlock *> worklist;
    for (auto &latch : loop.latches) {
      worklist.emplace_back(latch);
    }
    while (!worklist.empty()) {
      auto frontBlock = worklist.front();
      worklist.pop_front();
      if (!loop.blocks.emplace(frontBlock).second)
        continue;
      for (auto &predecessor : frontBlock->predecessors) {
        if (!loop.blocks.contains(predecessor)) {
          worklist.emplace_back(predecessor);
        }
      }
    }
    if (loop.preheader) {
      if (loop.preheader->successors.size() != 1 ||
          loop.header->predecessors.size() != loop.latches.size() + 1) {
        loop.preheader = nullptr;
      }
    }
  }
}
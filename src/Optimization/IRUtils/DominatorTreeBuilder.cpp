#include "DominatorTreeBuilder.hpp"
#include "IRGenerator.hpp"
#include <algorithm>

DominatorTreeBuilder::DominatorTreeBuilder(FunctionModule &function) {
  if (function.entry) {
    std::unordered_map<BasicBlock *, bool> visited;
    for (auto &[name, block] : function.basicBlocks) {
      visited.emplace(block.get(), false);
    }
    auto &order = reversePostOrder;
    auto dfs = [&](this auto &&self, BasicBlock *node) -> void {
      if (visited.at(node)) {
        return;
      }
      visited.at(node) = true;
      for (auto &successor : node->successors) {
        self(successor);
      }
      order.push_back(node);
    };
    dfs(function.entry);
    std::reverse(reversePostOrder.begin(), reversePostOrder.end());
    for (std::size_t i = 0; i < reversePostOrder.size(); ++i) {
      rpoIndex[reversePostOrder[i]] = i;
      domChildren.try_emplace(reversePostOrder[i]);
      dominanceFrontier.try_emplace(reversePostOrder[i]);
      if (reversePostOrder[i] == function.entry) {
        idom[reversePostOrder[i]] = function.entry;
      } else {
        idom[reversePostOrder[i]] = std::nullopt;
      }
    }
    auto intersect = [&](BasicBlock *leftBlock,
                         BasicBlock *rightBlock) -> BasicBlock * {
      while (leftBlock != rightBlock) {
        while (rpoIndex[leftBlock] > rpoIndex[rightBlock]) {
          leftBlock = *idom[leftBlock];
        }
        while (rpoIndex[leftBlock] < rpoIndex[rightBlock]) {
          rightBlock = *idom[rightBlock];
        }
      }
      return leftBlock;
    };
    while (true) {
      bool changed = false;
      for (auto &block : reversePostOrder) {
        if (block == function.entry) {
          continue;
        }
        std::optional<BasicBlock *> candidate = std::nullopt;
        for (auto &predecessor : block->predecessors) {
          if (!idom.at(predecessor)) {
            continue;
          } else if (!candidate) {
            candidate = predecessor;
          } else {
            candidate = intersect(*candidate, predecessor);
          }
        }
        if (candidate && candidate != idom.at(block)) {
          idom.at(block) = candidate;
          changed = true;
        }
      }
      if (!changed) {
        break;
      }
    }
    for (auto &block : reversePostOrder) {
      if (block != function.entry) {
        domChildren[*idom[block]].emplace_back(block);
      }
    }
    for (auto &block : reversePostOrder) {
      if (block->predecessors.size() < 2)
        continue;
      for (auto *pred : block->predecessors) {
        for (auto *runner = pred; runner != idom[block];
             runner = *idom[runner]) {
          dominanceFrontier[runner].insert(block);
        }
      }
    }
  }
}

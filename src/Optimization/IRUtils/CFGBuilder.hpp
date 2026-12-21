#pragma once
#include "IRGenerator.hpp"
#include <unordered_map>
#include <unordered_set>
#include <vector>

class CFGBuilder {

public:
  CFGBuilder(FunctionModule &function) {
    if (function.entry) {
      std::unordered_map<BasicBlock *, bool> visited;
      for (auto &[name, block] : function.basicBlocks) {
        visited.emplace(block.get(), false);
        block->successors.clear();
        block->predecessors.clear();
      }
      auto dfs = [&](this auto &&self, BasicBlock *node) -> void {
        if (visited.at(node)) {
          return;
        }
        visited.at(node) = true;
        auto &terminator = node->terminator;
        if (auto *brInst = dynamic_cast<BrInst *>(terminator.get())) {
          node->successors.emplace_back(brInst->jumpTarget);
        } else if (auto *condInst =
                       dynamic_cast<CondBrInst *>(terminator.get())) {
          node->successors.emplace_back(condInst->trueTarget);
          node->successors.emplace_back(condInst->falseTarget);
        }
        for (auto &successor : node->successors) {
          successor->predecessors.emplace_back(node);
          self(successor);
        }
      };
      dfs(function.entry);
      for (auto &[block, reachable] : visited) {
        if (reachable) {
          for (auto &phi : block->phis) {
            std::unordered_set<BasicBlock *> remaining(
                block->predecessors.begin(), block->predecessors.end());
            std::erase_if(phi->incoming, [&](const auto &incoming) {
              return remaining.erase(incoming.second) == 0;
            });
          }
        }
      }
      for (auto &[block, reachable] : visited) {
        if (!reachable) {
          function.basicBlocks.erase(block->blockName);
        }
      }
    }
  }
};

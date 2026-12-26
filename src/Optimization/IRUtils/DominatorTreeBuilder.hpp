#pragma once

#include "IRGenerator.hpp"
#include <cstddef>
#include <deque>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class DominatorTreeBuilder {
public:
  std::deque<BasicBlock *> reversePostOrder;
  std::unordered_map<BasicBlock *, std::size_t> rpoIndex;
  std::unordered_map<BasicBlock *, std::optional<BasicBlock *>> idom;
  std::unordered_map<BasicBlock *, std::vector<BasicBlock *>> domChildren;
  std::unordered_map<BasicBlock *, std::unordered_set<BasicBlock *>>
      dominanceFrontier;
  bool dominates(BasicBlock *dominator, BasicBlock *block) const {
    while (rpoIndex.at(block) > rpoIndex.at(dominator)) {
      block = *idom.at(block);
    }
    return block == dominator;
  }
  DominatorTreeBuilder(FunctionModule &function);
};

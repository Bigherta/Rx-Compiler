#pragma once

#include <cstddef>
#include <deque>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct BasicBlock;
struct FunctionModule;

class DominatorTreeBuilder {
public:
  std::deque<BasicBlock *> reversePostOrder;
  std::unordered_map<BasicBlock *, std::size_t> rpoIndex;
  std::unordered_map<BasicBlock *, std::optional<BasicBlock *>> idom;
  std::unordered_map<BasicBlock *, std::vector<BasicBlock *>> domChildren;
  std::unordered_map<BasicBlock *, std::unordered_set<BasicBlock *>>
      dominanceFrontier;
  DominatorTreeBuilder(FunctionModule &function);
};

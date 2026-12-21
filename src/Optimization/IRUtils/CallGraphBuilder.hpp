#pragma once

#include <cstddef>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "IRGenerator.hpp"

struct CallGraphNode {
  std::unordered_set<FunctionModule *> callees;
  std::size_t componentId = 0;
};

class CallGraph {
private:
  void buildCallGraph();
  void findSCC();
  IRModules *modules;
  std::unordered_map<std::string, FunctionModule *> functionByName;

public:
  std::unordered_map<FunctionModule *, CallGraphNode> nodes;

  std::vector<std::vector<FunctionModule *>> components;

  explicit CallGraph(IRModules &modules);

  FunctionModule *getFunctionByName(const std::string &name) const;

  bool sameSCC(FunctionModule *a, FunctionModule *b) const;
};

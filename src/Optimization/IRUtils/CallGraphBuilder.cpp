#include "CallGraphBuilder.hpp"

#include <algorithm>

CallGraph::CallGraph(IRModules &modules) : modules(&modules) {
  for (const auto &function : modules.functions) {
    functionByName.emplace(function->functionName, function.get());
  }
  buildCallGraph();
  findSCC();
}

void CallGraph::buildCallGraph() {
  for (const auto &function : modules->functions) {
    auto &callInfo = nodes[function.get()];
    for (const auto &[name, block] : function->basicBlocks) {
      for (const auto &inst : block->insts) {
        if (auto *call = dynamic_cast<CallInst *>(inst.get())) {
          callInfo.callees.insert(functionByName.at(call->calleeName));
        }
      }
    }
  }
}

void CallGraph::findSCC() {
  struct Visit {
    int discoveryTime = 0;
    int lowLink = 0;
    bool onStack = false;
  };
  std::unordered_map<FunctionModule *, Visit> visits;
  std::vector<FunctionModule *> stack;
  int timestamp = 0;
  auto &graph = nodes;
  auto &sccs = components;
  auto tarjan = [&](this auto &&self, FunctionModule *function) -> void {
    auto &node = visits[function];
    node.discoveryTime = node.lowLink = ++timestamp;
    stack.push_back(function);
    node.onStack = true;

    for (auto *callee : graph.at(function).callees) {
      auto &next = visits[callee];
      if (next.discoveryTime == 0) {
        self(callee);
        node.lowLink = std::min(node.lowLink, next.lowLink);
      } else if (next.onStack) {
        node.lowLink = std::min(node.lowLink, next.discoveryTime);
      }
    }
    if (node.lowLink != node.discoveryTime)
      return;

    // With caller -> callee edges, Tarjan emits callees first.
    auto &component = sccs.emplace_back();
    while (true) {
      auto *member = stack.back();
      stack.pop_back();
      visits.at(member).onStack = false;
      graph.at(member).componentId = sccs.size() - 1;
      component.push_back(member);
      if (member == function)
        break;
    }
  };

  for (const auto &function : modules->functions) {
    if (visits[function.get()].discoveryTime == 0)
      tarjan(function.get());
  }
}

bool CallGraph::sameSCC(FunctionModule *a, FunctionModule *b) const {
  return nodes.at(a).componentId == nodes.at(b).componentId;
}

FunctionModule *CallGraph::getFunctionByName(const std::string &name) const {
  const auto it = functionByName.find(name);
  return it == functionByName.end() ? nullptr : it->second;
}

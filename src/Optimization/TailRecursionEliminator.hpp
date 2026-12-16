#pragma once

#include "CFGOptimizer.hpp"
#include "IRGenerator.hpp"
#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

class TailRecursionEliminator {
  struct TailCall {
    BasicBlock *block;
    CallInst *call;
  };

public:
  explicit TailRecursionEliminator(FunctionModule &function) {
    auto *header = function.entry;
    std::vector<TailCall> sites;
    for (const auto &[name, block] : function.basicBlocks) {
      auto *ret = dynamic_cast<ReturnInst *>(block->terminator.get());
      if (!ret || block->insts.empty()) {
        continue;
      }
      auto *call = dynamic_cast<CallInst *>(block->insts.back().get());
      if (call && call->calleeName == function.functionName &&
          ret->returnValue == call->resultPtr) {
        sites.push_back({block.get(), call});
      }
    } // Collect recursive calls whose results are returned directly.
    if (sites.empty()) {
      return;
    }

    std::size_t callCount = 0;
    for (const auto &[name, block] : function.basicBlocks) {
      for (const auto &inst : block->insts) {
        // Skip functions that allocate stack space with alloca.
        if (dynamic_cast<AllocaInst *>(inst.get())) {
          return;
        }
        if (dynamic_cast<CallInst *>(inst.get())) {
          ++callCount;
        }
      }
    }

    auto entry = std::make_unique<BasicBlock>("tre.entry");
    entry->terminator = std::make_unique<BrInst>(header);
    auto [it, inserted] =
        function.basicBlocks.emplace(entry->blockName, std::move(entry));
    function.entry = it->second.get();

    // Reuse the parameter names for phi results so existing uses stay valid.
    for (std::size_t i = 0; i < function.paramTypes.size(); ++i) {
      auto &[type, param] = function.paramTypes[i];
      auto result = param;
      param.SSAName = "tre.arg." + std::to_string(i);
      std::vector<std::pair<Operand, BasicBlock *>> incoming;
      incoming.reserve(sites.size() + 1);
      incoming.emplace_back(param, function.entry);
      for (const auto &site : sites) {
        incoming.emplace_back(site.call->params[i].second, site.block);
      }
      header->phis.emplace_back(std::make_unique<PhiInst>(
          result, std::make_unique<TypeModule>(*type), std::move(incoming)));
    }

    for (const auto &site : sites) {
      site.block->insts.pop_back();
      site.block->terminator = std::make_unique<BrInst>(header);
    }
    function.hasCall = callCount > sites.size();
    CFGBuilder rebuild(function);
  }
};

#pragma once

#include "Assemble.hpp"
#include "IRBaseVisitor.hpp"
#include "IRGenerator.hpp"
#include <algorithm>
#include <any>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

struct LiveRange {
  int startPoint;
  int endPoint;
};

struct LiveInterval {
  std::vector<LiveRange> liveRanges;
  std::optional<Register> regId;
  bool crossCall = false;
  int startPoint() const { return liveRanges.front().startPoint; }
  int endPoint() const { return liveRanges.front().endPoint; }
  void addRange(int start, int end) {
    if (liveRanges.empty()) {
      liveRanges.emplace_back(start, end);
    } else {
      liveRanges.front().startPoint =
          std::min(start, liveRanges.front().startPoint);
      liveRanges.front().endPoint = std::max(end, liveRanges.front().endPoint);
    }
  }
};

struct BlockLiveInfo {
  int startPoint;
  int endPoint;

  std::unordered_set<std::string> use;
  std::unordered_set<std::string> def;
  std::unordered_set<std::string> liveIn;
  std::unordered_set<std::string> liveOut;
};

struct InstLiveInfo {
  int position;
  std::vector<std::string> uses;
  std::optional<std::string> def;
  void addUse(const Operand &operand) {
    if (const auto *ssa = std::get_if<Operand::SSA>(&operand.operand);
        ssa && ssa->SSAName != "poison") {
      uses.emplace_back(ssa->SSAName);
    }
  }
};

class LiveAnalyzer : public IRBaseVisitor {

  std::vector<BasicBlock *> reversePostOrder;

  std::unordered_map<BasicBlock *, BlockLiveInfo> blockInfo;

  std::unordered_map<Instruction *, InstLiveInfo> instInfo;

  std::unordered_map<std::string, LiveInterval> intervals;

  std::unordered_set<std::string> stackOnly;

  std::map<std::pair<BasicBlock *, BasicBlock *>,
           std::unordered_set<std::string>>
      phiUses;

  std::unordered_map<CallInst *, std::vector<std::string>> liveAcrossCalls;

  void markStackOnlyIfAggregate(const Operand::SSA &ssa,
                                const TypeModule &type) {
    if (type.kind == llvmTypeKind::Array || type.kind == llvmTypeKind::Struct) {
      stackOnly.emplace(ssa.SSAName);
    }
  }

public:
  auto &getIntervals(this auto &self) { return self.intervals; }
  const auto &getStackOnly() const { return stackOnly; }
  const auto &getLiveAcrossCalls() const { return liveAcrossCalls; }

  LiveAnalyzer(FunctionModule &function) {
    if (function.entry) {
      // Compute the reverse postorder of reachable blocks.
      std::unordered_map<BasicBlock *, bool> visited;
      for (auto &[name, block] : function.basicBlocks) {
        visited.emplace(block.get(), false);
      }
      auto dfs = [&visited, &order = reversePostOrder](
                     this auto &&self, BasicBlock *node) -> void {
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

      // Assign separate positions to each instruction's uses and definition.
      int cursor = 0;
      for (auto *block : reversePostOrder) {
        auto &info = blockInfo[block];
        info.startPoint = cursor;
        for (auto &inst : block->insts) {
          instInfo[inst.get()].position = cursor;
          cursor += 2;
        }
        instInfo[block->terminator.get()].position = cursor;
        cursor += 2;
        info.endPoint = cursor;
      }

      // Record uses and definitions for each instruction and basic block.
      for (const auto &[type, param] : function.paramTypes) {
        markStackOnlyIfAggregate(param, *type);
      }
      auto recordUse = [&](const std::string &name, BlockLiveInfo &info) {
        if (!info.def.contains(name)) {
          info.use.emplace(name);
        }
      };
      auto recordDef = [&](const std::string &name, BlockLiveInfo &info) {
        info.def.emplace(name);
      };
      auto recordInBlock = [&](const auto &inst, const auto &block) {
        auto &data = instInfo.at(inst.get());
        for (const auto &name : data.uses)
          recordUse(name, blockInfo[block.get()]);
        if (data.def)
          recordDef(*data.def, blockInfo[block.get()]);
      };
      for (auto &[name, block] : function.basicBlocks) {
        for (auto &phi : block->phis) {
          instInfo[phi.get()].def.emplace(phi->resultSSA.SSAName);
          markStackOnlyIfAggregate(phi->resultSSA, *phi->type);
          recordDef(phi->resultSSA.SSAName, blockInfo[block.get()]);
          for (auto &[operand, incomeBlock] : phi->incoming) {
            if (std::holds_alternative<Operand::SSA>(operand.operand)) {
              const auto &ssaName =
                  std::get<Operand::SSA>(operand.operand).SSAName;
              if (ssaName != "poison") {
                phiUses[{incomeBlock, block.get()}].emplace(ssaName);
              }
            }
          }
        }
        for (auto &inst : block->insts) {
          inst->accept(this);
          recordInBlock(inst, block);
        }
        block->terminator->accept(this);
        recordInBlock(block->terminator, block);
      }
      // Propagate liveness backward through the control-flow graph.
      std::deque<std::pair<BasicBlock *, const std::string &>> workQueue;
      auto addLiveIn = [&](BasicBlock *block, const std::string &name) {
        auto &info = blockInfo.at(block);
        if (info.liveIn.emplace(name).second) {
          workQueue.emplace_back(block, name);
        }
      };
      auto addLiveOut = [&](BasicBlock *block, const std::string &name) {
        auto &info = blockInfo.at(block);
        if (!info.liveOut.emplace(name).second) {
          return;
        }
        if (!info.def.contains(name)) {
          addLiveIn(block, name);
        }
      };
      for (auto *block : reversePostOrder) {
        auto &info = blockInfo.at(block);
        for (const auto &name : info.use) {
          addLiveIn(block, name);
        }
      }
      for (const auto &[edge, names] : phiUses) {
        auto *pred = edge.first;
        for (const auto &name : names) {
          addLiveOut(pred, name);
        }
      }
      while (!workQueue.empty()) {
        auto [block, name] = std::move(workQueue.back());
        workQueue.pop_back();
        for (auto *pred : block->predecessors) {
          addLiveOut(pred, name);
        }
      }
      // Scan each block backward to construct live ranges.
      std::unordered_map<std::string, int> liveEndWithUnknownStart;
      auto processDef = [&](const std::string &name, int start) {
        bool usedAfter = liveEndWithUnknownStart.contains(name);
        auto end = usedAfter ? liveEndWithUnknownStart[name] : start + 1;
        intervals[name].addRange(start, end);
        if (usedAfter) {
          liveEndWithUnknownStart.erase(name);
        }
      };
      auto processInst = [&](Instruction *inst) {
        auto &info = instInfo.at(inst);
        if (info.def) {
          processDef(*info.def, info.position + 1);
        }

        if (auto *call = dynamic_cast<CallInst *>(inst)) {
          // Record the call edge even when no values are live across the call.
          auto &across = liveAcrossCalls[call];
          for (const auto &[name, end] : liveEndWithUnknownStart) {
            intervals[name].crossCall = true;
            across.push_back(name);
          }
        }

        for (auto &use : info.uses) {
          liveEndWithUnknownStart.try_emplace(use, info.position + 1);
        }
      };
      std::reverse(reversePostOrder.begin(), reversePostOrder.end());
      for (auto *block : reversePostOrder) {
        auto &info = blockInfo.at(block);
        for (const auto &name : info.liveOut) {
          liveEndWithUnknownStart[name] = info.endPoint;
        }
        processInst(block->terminator.get());
        for (auto iterator = block->insts.rbegin();
             iterator != block->insts.rend(); ++iterator) {
          processInst((*iterator).get());
        }
        for (auto &phi : block->phis) {
          processDef(phi->resultSSA.SSAName, info.startPoint);
        }
        for (auto &[name, end] : liveEndWithUnknownStart) {
          intervals[name].addRange(info.startPoint, end);
        }
        liveEndWithUnknownStart.clear();
      }
    }
  }
  std::any visitAllocaInst(AllocaInst *) override;
  std::any visitLoadInst(LoadInst *) override;
  std::any visitStoreInst(StoreInst *) override;
  std::any visitBinaryInst(BinaryInst *) override;
  std::any visitICmpInst(ICmpInst *) override;
  std::any visitCastInst(CastInst *) override;
  std::any visitCallInst(CallInst *) override;
  std::any visitGEPInst(GEPInst *) override;
  std::any visitInsertvalueInst(InsertvalueInst *) override;
  std::any visitExtractvalueInst(ExtractvalueInst *) override;
  std::any visitBrInst(BrInst *) override;
  std::any visitCondInst(CondInst *) override;
  std::any visitReturnInst(ReturnInst *) override;
};

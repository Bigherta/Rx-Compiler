#include "LiveAnalyzer.hpp"
#include <algorithm>
#include <deque>
#include <limits>
#include <variant>

int LiveInterval::startPoint() const { return liveRanges.front().startPoint; }

int LiveInterval::endPoint() const { return liveRanges.back().endPoint; }

void LiveInterval::addRange(int start, int end) {
  if (liveRanges.empty() || end < liveRanges.back().startPoint) {
    liveRanges.emplace_back(start, end);
    return;
  }

  auto &last = liveRanges.back();
  last.startPoint = std::min(start, last.startPoint);
  last.endPoint = std::max(end, last.endPoint);
}

void InstLiveInfo::addUse(const Operand &operand) {
  if (const auto *ssa = std::get_if<Operand::SSA>(&operand.operand);
      ssa && ssa->SSAName != "poison") {
    uses.emplace_back(ssa->SSAName);
  }
}

void LiveAnalyzer::markStackOnlyIfAggregate(const Operand::SSA &ssa,
                                            const TypeModule &type) {
  if (type.kind == LLVMTypeKind::Array || type.kind == LLVMTypeKind::Struct) {
    stackOnly.emplace(ssa.SSAName);
  }
}

std::unordered_map<std::string, LiveInterval> &LiveAnalyzer::getIntervals() & {
  return intervals;
}

const std::unordered_map<std::string, LiveInterval> &
LiveAnalyzer::getIntervals() const & {
  return intervals;
}

const std::unordered_set<std::string> &LiveAnalyzer::getStackOnly() const {
  return stackOnly;
}

const std::unordered_map<CallInst *, std::vector<std::string>> &
LiveAnalyzer::getLiveAcrossCalls() const {
  return liveAcrossCalls;
}

LiveAnalyzer::LiveAnalyzer(FunctionModule &function) {
  if (function.entry) {
    // Compute the reverse postorder of reachable blocks.
    std::unordered_map<BasicBlock *, bool> visited;
    for (auto &[name, block] : function.basicBlocks) {
      visited.emplace(block.get(), false);
    }
    auto dfs = [&visited, &order = reversePostOrder](this auto &&self,
                                                     BasicBlock *node) -> void {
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
        // Every call needs a saveSet, even when no values live across it.
        auto &across = liveAcrossCalls[call];
        for (const auto &[name, end] : liveEndWithUnknownStart) {
          across.push_back(name);
        }
      }

      for (auto &use : info.uses) {
        liveEndWithUnknownStart.try_emplace(use, info.position + 1);
        intervals[use].usePositions.emplace_back(info.position);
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
        for (auto &[operand, pred] : phi->incoming) {
          if (auto *ssa = std::get_if<Operand::SSA>(&operand.operand);
              ssa && ssa->SSAName != "poison") {
            intervals[ssa->SSAName].usePositions.emplace_back(
                blockInfo.at(pred).endPoint - 1);
          }
        }
      }
      for (auto &[name, end] : liveEndWithUnknownStart) {
        intervals[name].addRange(info.startPoint, end);
      }
      liveEndWithUnknownStart.clear();
    }
    for (auto &[ssa, interval] : intervals) {
      std::sort(interval.usePositions.begin(), interval.usePositions.end());
      std::reverse(interval.liveRanges.begin(), interval.liveRanges.end());
    }
  }
}

int LiveInterval::nextUseAtOrAfter(int position) const {
  auto it =
      std::lower_bound(usePositions.begin(), usePositions.end(), position);
  return it == usePositions.end() ? std::numeric_limits<int>::max() : *it;
}

std::any LiveAnalyzer::visitAllocaInst(AllocaInst *inst) {
  instInfo[inst].def = inst->ptrSSA.SSAName;
  stackOnly.emplace(inst->ptrSSA.SSAName);
  return {};
}

std::any LiveAnalyzer::visitLoadInst(LoadInst *inst) {
  auto &info = instInfo[inst];
  info.addUse(inst->ptrSSA);
  info.def = inst->resultSSA.SSAName;
  markStackOnlyIfAggregate(inst->resultSSA, *inst->loadType);
  return {};
}

std::any LiveAnalyzer::visitStoreInst(StoreInst *inst) {
  auto &info = instInfo[inst];
  info.addUse(inst->ptrSSA);
  info.addUse(inst->storeValue);
  return {};
}

std::any LiveAnalyzer::visitBinaryInst(BinaryInst *inst) {
  auto &info = instInfo[inst];
  info.addUse(inst->leftChild);
  info.addUse(inst->rightChild);
  info.def = inst->resultPtr.SSAName;
  return {};
}

std::any LiveAnalyzer::visitICmpInst(ICmpInst *inst) {
  auto &info = instInfo[inst];
  info.addUse(inst->leftChild);
  info.addUse(inst->rightChild);
  info.def = inst->resultPtr.SSAName;
  return {};
}

std::any LiveAnalyzer::visitCastInst(CastInst *inst) {
  auto &info = instInfo[inst];
  info.addUse(inst->castObj);
  info.def = inst->resultPtr.SSAName;
  return {};
}

std::any LiveAnalyzer::visitCallInst(CallInst *inst) {
  auto &info = instInfo[inst];
  for (const auto &[type, param] : inst->params) {
    info.addUse(param);
  }
  if (inst->resultPtr) {
    info.def = inst->resultPtr->SSAName;
    markStackOnlyIfAggregate(*inst->resultPtr, *inst->resultType);
  }
  return {};
}

std::any LiveAnalyzer::visitGEPInst(GEPInst *inst) {
  auto &info = instInfo[inst];
  info.addUse(inst->initialPtr);
  for (const auto &index : inst->indexOfElements) {
    info.addUse(index);
  }
  info.def = inst->resultPtr.SSAName;
  return {};
}

std::any LiveAnalyzer::visitInsertValueInst(InsertValueInst *inst) {
  auto &info = instInfo[inst];
  info.addUse(inst->aggregatePtr);
  info.addUse(inst->newElementValue);
  info.def = inst->resultPtr.SSAName;
  stackOnly.emplace(inst->resultPtr.SSAName);
  return {};
}

std::any LiveAnalyzer::visitExtractValueInst(ExtractValueInst *inst) {
  auto &info = instInfo[inst];
  info.addUse(inst->aggregateValue);
  info.def = inst->resultPtr.SSAName;
  markStackOnlyIfAggregate(inst->resultPtr, *inst->extractType);
  return {};
}

std::any LiveAnalyzer::visitBrInst(BrInst *) { return {}; }

std::any LiveAnalyzer::visitCondBrInst(CondBrInst *inst) {
  instInfo[inst].addUse(inst->cond);
  return {};
}

std::any LiveAnalyzer::visitReturnInst(ReturnInst *inst) {
  if (inst->returnValue) {
    instInfo[inst].addUse(*inst->returnValue);
  }
  return {};
}

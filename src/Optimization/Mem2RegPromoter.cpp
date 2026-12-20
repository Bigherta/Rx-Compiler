#include "Mem2RegPromoter.hpp"
#include "IRGenerator.hpp"
#include "ReplacementOptimizer.hpp"
#include <algorithm>
#include <cstddef>
#include <memory>
#include <utility>
#include <variant>

Mem2RegReplacer::Mem2RegReplacer(
    std::unordered_map<std::string, Operand> &replacements)
    : replacements(replacements) {}

std::any Mem2RegReplacer::visitOperand(Operand *operand) {
  ReplacementOptimizer::resolveReplacement(*operand, replacements);
  return {};
}

void Mem2RegReplacer::replacePointer(Operand::SSA &ptr) {
  auto it = replacements.find(ptr.SSAName);
  if (it != replacements.end()) {
    it->second.accept(this);
    ptr = std::get<Operand::SSA>(it->second.operand);
  }
}

std::any Mem2RegReplacer::visitPhiInst(PhiInst *inst) {
  for (auto &[value, predecessor] : inst->incoming) {
    value.accept(this);
  }
  return {};
}

std::any Mem2RegReplacer::visitBinaryInst(BinaryInst *inst) {
  inst->leftChild.accept(this);
  inst->rightChild.accept(this);
  return {};
}

std::any Mem2RegReplacer::visitICmpInst(ICmpInst *inst) {
  inst->leftChild.accept(this);
  inst->rightChild.accept(this);
  return {};
}

std::any Mem2RegReplacer::visitCastInst(CastInst *inst) {
  inst->castObj.accept(this);
  return {};
}

std::any Mem2RegReplacer::visitCallInst(CallInst *inst) {
  for (auto &[type, argument] : inst->params) {
    argument.accept(this);
  }
  return {};
}

std::any Mem2RegReplacer::visitLoadInst(LoadInst *inst) {
  replacePointer(inst->ptrSSA);
  return {};
}

std::any Mem2RegReplacer::visitStoreInst(StoreInst *inst) {
  replacePointer(inst->ptrSSA);
  inst->storeValue.accept(this);
  return {};
}

std::any Mem2RegReplacer::visitGEPInst(GEPInst *inst) {
  replacePointer(inst->initialPtr);
  for (auto &index : inst->indexOfElements) {
    index.accept(this);
  }
  return {};
}

std::any Mem2RegReplacer::visitInsertvalueInst(InsertvalueInst *inst) {
  inst->newElementValue.accept(this);
  return {};
}

std::any Mem2RegReplacer::visitCondInst(CondInst *inst) {
  inst->cond.accept(this);
  return {};
}

std::any Mem2RegReplacer::visitReturnInst(ReturnInst *inst) {
  if (inst->returnValue) {
    inst->returnValue->accept(this);
  }
  return {};
}

MemorySlot::MemorySlot(AllocaInst *alloca) : allocaInst(alloca) {}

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

void Mem2RegPromoter::rename(BasicBlock *block,
                             const DominatorTreeBuilder &builder) {
  std::deque<const std::string *> pushedList;
  auto push = [&](const std::string &name, const Operand &operand) {
    valueStacks[name].emplace_back(operand);
    pushedList.push_back(&name);
  };
  auto checkEligibility = [&](const std::string &name) {
    return slotMap.contains(name) && slotMap.at(name).eligible;
  };
  for (auto &[name, inst] : phiFor[block]) {
    push(name, inst->resultSSA);
  }
  for (auto &inst : block->insts) {
    if (auto *loadInst = dynamic_cast<LoadInst *>(inst.get());
        loadInst && checkEligibility(loadInst->ptrSSA.SSAName)) {
      const auto &topOperand = valueStacks[loadInst->ptrSSA.SSAName].back();
      replacements.emplace(loadInst->resultSSA.SSAName, topOperand);
      toErase.emplace(inst.get());
    } else if (auto *storeInst = dynamic_cast<StoreInst *>(inst.get());
               storeInst && checkEligibility((storeInst->ptrSSA.SSAName))) {
      auto valueOperand = storeInst->storeValue;
      ReplacementOptimizer::resolveReplacement(valueOperand, replacements);
      push(storeInst->ptrSSA.SSAName, valueOperand);
      toErase.emplace(inst.get());
    }
  }
  for (auto &successor : block->successors) {
    for (auto &[name, inst] : phiFor[successor]) {
      inst->incoming.emplace_back(valueStacks[name].back(), block);
    }
  }
  for (auto &children : builder.domChildren.at(block)) {
    rename(children, builder);
  }
  for (auto &name : pushedList) {
    valueStacks.at(*name).pop_back();
  }
}

auto Mem2RegPromoter::getScalarAlloca(Instruction *inst) -> AllocaInst * {
  auto *alloca = dynamic_cast<AllocaInst *>(inst);
  if (alloca && (alloca->allocaType->kind == llvmTypeKind::I32 ||
                 alloca->allocaType->kind == llvmTypeKind::I8)) {
    return alloca;
  }
  return nullptr;
}

void SlotChecker::checkEligibility(const Operand &operand) {
  if (const auto *ssa = std::get_if<Operand::SSA>(&operand.operand)) {
    auto slot = slotMap.find(ssa->SSAName);
    if (slot != slotMap.end()) {
      slot->second.eligible = false;
    }
  }
}

SlotChecker::SlotChecker(std::unordered_map<std::string, MemorySlot> &slots)
    : slotMap(slots) {}

Mem2RegPromoter::Mem2RegPromoter(FunctionModule *function)
    : Mem2RegPromoter(function, DominatorTreeBuilder(*function)) {}

Mem2RegPromoter::Mem2RegPromoter(FunctionModule *function,
                                 const DominatorTreeBuilder &builder) {
  if (!function->entry) {
    return;
  }
  for (const auto &inst : function->entry->insts) {
    if (auto *alloca = getScalarAlloca(inst.get())) {
      slotMap.try_emplace(alloca->ptrSSA.SSAName, alloca);
    }
  }
  for (auto &[name, block] : function->basicBlocks) {
    if (block.get() == function->entry) {
      continue;
    }
    auto &insts = block->insts;
    for (std::size_t i = 0; i + 1 < insts.size(); ++i) {
      auto *alloca = getScalarAlloca(insts[i].get());
      if (!alloca) {
        continue;
      }
      auto *store = dynamic_cast<StoreInst *>(insts[i + 1].get());
      if (store && store->ptrSSA.SSAName == alloca->ptrSSA.SSAName &&
          store->storeType->kind == alloca->allocaType->kind) {
        slotMap.try_emplace(alloca->ptrSSA.SSAName, alloca);
      }
    }
  }
  SlotChecker checker(slotMap);
  function->accept(&checker);
  std::vector<std::unique_ptr<Instruction>> moved;
  for (auto &[name, block] : function->basicBlocks) {
    if (block.get() == function->entry) {
      continue;
    }
    for (auto &inst : block->insts) {
      if (auto *alloca = dynamic_cast<AllocaInst *>(inst.get())) {
        auto slot = slotMap.find(alloca->ptrSSA.SSAName);
        if (slot != slotMap.end() && slot->second.eligible) {
          moved.emplace_back(std::move(inst));
        }
      }
    }
    std::erase(block->insts, nullptr);
  }
  if (!moved.empty()) {
    auto &entryInsts = function->entry->insts;
    moved.reserve(moved.size() + entryInsts.size());
    for (auto &inst : entryInsts) {
      moved.push_back(std::move(inst));
    }
    entryInsts = std::move(moved);
  }

  for (auto &[name, slot] : slotMap) {
    if (slot.eligible) {
      slot.liveInBlocks = slot.loadBeforeStoreBlocks;
      std::deque<BasicBlock *> workQueue(slot.liveInBlocks.begin(),
                                         slot.liveInBlocks.end());
      while (!workQueue.empty()) {
        auto *block = workQueue.back();
        workQueue.pop_back();
        for (auto *pred : block->predecessors) {
          if (slot.defBlocks.contains(pred)) {
            continue;
          }
          if (slot.liveInBlocks.emplace(pred).second) {
            workQueue.emplace_back(pred);
          }
        }
      }
      if (slot.liveInBlocks.contains(function->entry)) {
        slot.eligible = false;
      }
    }
  }
  std::size_t phiCounter = 0;
  auto generatePhiSSA = [&](const std::string name) {
    return Operand::SSA{"_" + name + std::to_string(phiCounter++) + ".phi"};
  };
  for (auto &[name, slot] : slotMap) {
    if (!slot.eligible) {
      continue;
    }
    toErase.emplace(slot.allocaInst);
    std::deque<BasicBlock *> workQueue(slot.defBlocks.begin(),
                                       slot.defBlocks.end());
    while (!workQueue.empty()) {
      auto *block = workQueue.front();
      workQueue.pop_front();
      for (auto *frontierBlock : builder.dominanceFrontier.at(block)) {
        if (!slot.liveInBlocks.contains(frontierBlock)) {
          continue;
        }
        if (phiFor[frontierBlock].contains(name)) {
          continue;
        }
        frontierBlock->phis.emplace_back(std::make_unique<PhiInst>(
            generatePhiSSA(name),
            std::make_unique<TypeModule>(*slot.allocaInst->allocaType),
            std::vector<std::pair<Operand, BasicBlock *>>()));
        phiFor[frontierBlock][name] = frontierBlock->phis.back().get();
        if (!slot.defBlocks.contains(frontierBlock)) {
          workQueue.push_back(frontierBlock);
        }
      }
    }
  }
  rename(function->entry, builder);
  if (!replacements.empty()) {
    Mem2RegReplacer replacer(replacements);
    function->accept(&replacer);
  }
  for (auto &[name, block] : function->basicBlocks) {
    std::erase_if(block->insts, [&](const auto &inst) {
      return toErase.contains(inst.get());
    });
  }
  slotMap.clear();
  replacements.clear();
  toErase.clear();
  phiFor.clear();
  valueStacks.clear();
}

std::any SlotChecker::visitBasicBlock(BasicBlock *block) {
  currentBlock = block;
  return IRBaseVisitor::visitBasicBlock(block);
}

std::any SlotChecker::visitPhiInst(PhiInst *inst) {
  for (const auto &[operand, block] : inst->incoming) {
    checkEligibility(operand);
  }
  return {};
}

std::any SlotChecker::visitLoadInst(LoadInst *inst) {
  auto iterator = slotMap.find(inst->ptrSSA.SSAName);
  if (iterator != slotMap.end() && iterator->second.eligible) {
    auto &slot = iterator->second;
    if (inst->loadType->kind == slot.allocaInst->allocaType->kind) {
      if (!slot.defBlocks.contains(currentBlock)) {
        slot.loadBeforeStoreBlocks.emplace(currentBlock);
      }
    } else {
      slot.eligible = false;
    }
  }
  return {};
}

std::any SlotChecker::visitStoreInst(StoreInst *inst) {
  checkEligibility(inst->storeValue);
  auto iterator = slotMap.find(inst->ptrSSA.SSAName);
  if (iterator != slotMap.end() && iterator->second.eligible) {
    auto &slot = iterator->second;
    if (slot.allocaInst->allocaType->kind == inst->storeType->kind) {
      slot.defBlocks.emplace(currentBlock);
    } else {
      slot.eligible = false;
    }
  }
  return {};
}

std::any SlotChecker::visitBinaryInst(BinaryInst *inst) {
  checkEligibility(inst->leftChild);
  checkEligibility(inst->rightChild);
  return {};
}

std::any SlotChecker::visitICmpInst(ICmpInst *inst) {
  checkEligibility(inst->leftChild);
  checkEligibility(inst->rightChild);
  return {};
}

std::any SlotChecker::visitCastInst(CastInst *inst) {
  checkEligibility(inst->castObj);
  return {};
}

std::any SlotChecker::visitCallInst(CallInst *inst) {
  for (const auto &param : inst->params) {
    checkEligibility(param.second);
  }
  return {};
}

std::any SlotChecker::visitGEPInst(GEPInst *inst) {
  checkEligibility(inst->initialPtr);
  for (const auto &operand : inst->indexOfElements) {
    checkEligibility(operand);
  }
  return {};
}

std::any SlotChecker::visitInsertvalueInst(InsertvalueInst *inst) {
  checkEligibility(inst->aggregatePtr);
  checkEligibility(inst->newElementValue);
  return {};
}

std::any SlotChecker::visitExtractvalueInst(ExtractvalueInst *inst) {
  checkEligibility(inst->aggregateValue);
  return {};
}

std::any SlotChecker::visitCondInst(CondInst *inst) {
  checkEligibility(inst->cond);
  return {};
}

std::any SlotChecker::visitReturnInst(ReturnInst *inst) {
  if (inst->returnValue) {
    checkEligibility(*inst->returnValue);
  }
  return {};
}

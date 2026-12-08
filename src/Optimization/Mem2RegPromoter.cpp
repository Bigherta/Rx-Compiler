#include "Mem2RegPromoter.hpp"
#include "IRGenerator.hpp"
#include <cstddef>
#include <cstdio>
#include <memory>
#include <unordered_map>

std::any Mem2RegPromoter::visitFunctionModule(FunctionModule *function) {
  if (!function->entry) {
    return {};
  }
  currentFunction = function;
  for (const auto &inst : function->entry->insts) {
    if (auto *allocaInst = dynamic_cast<AllocaInst *>(inst.get())) {
      if (allocaInst->allocaType->kind == llvmTypeKind::I32 ||
          allocaInst->allocaType->kind == llvmTypeKind::I8) {
        slotMap.emplace(allocaInst->ptrSSA.SSAName, MemorySlot(allocaInst));
      }
    }
  }
  for (auto &[name, block] : function->basicBlocks) {
    block->accept(this);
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
  DominatorTreeBuilder builder(*function);
  std::size_t phiCounter = 0;
  auto generatePhiSSA = [&](const std::string name) {
    return Operand::SSA{"_" + name + std::to_string(phiCounter++) + ".phi"};
  };
  for (auto &[name, slot] : slotMap) {
    if (!slot.eligible) {
      continue;
    }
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
  rename(function->entry, &builder);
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
  return {};
}

std::any Mem2RegPromoter::visitBasicBlock(BasicBlock *block) {
  currentBlock = block;
  for (auto &inst : block->phis) {
    inst->accept(this);
  }
  for (auto &inst : block->insts) {
    inst->accept(this);
  }
  block->terminator->accept(this);
  return {};
}

std::any Mem2RegPromoter::visitPhiInst(PhiInst *inst) {
  for (const auto &[operand, block] : inst->incoming) {
    checkEligibility(operand);
  }
  return {};
}

std::any Mem2RegPromoter::visitLoadInst(LoadInst *inst) {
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

std::any Mem2RegPromoter::visitStoreInst(StoreInst *inst) {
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

std::any Mem2RegPromoter::visitBinaryInst(BinaryInst *inst) {
  checkEligibility(inst->leftChild);
  checkEligibility(inst->rightChild);
  return {};
}

std::any Mem2RegPromoter::visitICmpInst(ICmpInst *inst) {
  checkEligibility(inst->leftChild);
  checkEligibility(inst->rightChild);
  return {};
}

std::any Mem2RegPromoter::visitCastInst(CastInst *inst) {
  checkEligibility(inst->castObj);
  return {};
}

std::any Mem2RegPromoter::visitCallInst(CallInst *inst) {
  for (const auto &param : inst->params) {
    checkEligibility(param.second);
  }
  return {};
}

std::any Mem2RegPromoter::visitGEPInst(GEPInst *inst) {
  checkEligibility(inst->initialPtr);
  for (const auto &operand : inst->indexOfElements) {
    checkEligibility(operand);
  }
  return {};
}

std::any Mem2RegPromoter::visitInsertvalueInst(InsertvalueInst *inst) {
  checkEligibility(inst->aggregatePtr);
  checkEligibility(inst->newElementValue);
  return {};
}

std::any Mem2RegPromoter::visitExtractvalueInst(ExtractvalueInst *inst) {
  checkEligibility(inst->aggregateValue);
  return {};
}

std::any Mem2RegPromoter::visitCondInst(CondInst *inst) {
  checkEligibility(inst->cond);
  return {};
}

std::any Mem2RegPromoter::visitReturnInst(ReturnInst *inst) {
  if (inst->returnValue) {
    checkEligibility(*inst->returnValue);
  }
  return {};
}

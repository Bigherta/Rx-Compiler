#include "Mem2RegPromoter.hpp"
#include "IRGenerator.hpp"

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
  for (auto &[ssaName, slot] : slotMap) {
    if (slot.eligible && slot.init) {
      toErase.emplace(slot.allocaInst);
      toErase.emplace(slot.init);
      for (auto &loadInst : slot.loads) {
        replacements.emplace(loadInst->resultSSA.SSAName,
                             slot.init->storeValue);
        toErase.emplace(loadInst);
      }
    }
  }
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
    if (!slot.init && currentBlock == currentFunction->entry) {
      slot.eligible = false;
    } else {
      if (inst->loadType->kind == slot.allocaInst->allocaType->kind) {
        slot.loads.emplace_back(inst);
      } else{
        slot.eligible = false;
      }
    }
  }
  return {};
}

std::any Mem2RegPromoter::visitStoreInst(StoreInst *inst) {
  checkEligibility(inst->storeValue);
  auto iterator = slotMap.find(inst->ptrSSA.SSAName);
  if (iterator != slotMap.end() && iterator->second.eligible) {
    auto &slot = iterator->second;
    if (!slot.init && currentBlock == currentFunction->entry &&
        slot.allocaInst->allocaType->kind == inst->storeType->kind) {
      slot.init = inst;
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

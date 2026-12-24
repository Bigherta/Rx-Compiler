#include "SROAOptimizer.hpp"
#include <variant>

AggregateSlot::AggregateSlot(AllocaInst *alloca, StructModule *module)
    : allocaInst(alloca), structInfo(module) {}

SROAOptimizer::SROAOptimizer(IRModules &modules, FunctionModule &function)
    : modules(modules), function(function) {
  if (!function.entry) {
    return;
  }
  collectAllocas();
  if (slots.empty()) {
    return;
  }
  collectGEPs();
  checkEligibility();
  replace();
  rewriteInstructions();
}

bool SROAOptimizer::isCandidate(const AllocaInst &inst) const {
  const auto &type = inst.allocaType;
  if (type->kind != LLVMTypeKind::Struct || !type->structName) {
    return false;
  }
  auto it = modules.structModuleMap.find(*type->structName);
  if (it == modules.structModuleMap.end()) {
    return false;
  }
  return isStructEligible(it->second);
}

void SROAOptimizer::collectAllocas() {
  for (const auto &inst : function.entry->insts) {
    auto *alloca = dynamic_cast<AllocaInst *>(inst.get());
    if (alloca && isCandidate(*alloca)) {
      auto *module =
          modules.structModuleMap.at(*alloca->allocaType->structName);
      slots.try_emplace(alloca->ptrSSA.SSAName, alloca, module);
    }
  }
}

void SROAOptimizer::collectGEPs() {
  // Collect direct field addresses before checking uses in other blocks.
  for (const auto &[_, block] : function.basicBlocks) {
    for (const auto &inst : block->insts) {
      const auto *gep = dynamic_cast<const GEPInst *>(inst.get());
      if (!gep) {
        continue;
      }
      auto it = slots.find(gep->initialPtr.SSAName);
      if (it == slots.end()) {
        continue;
      }
      const auto &[base, slot] = *it;
      const auto &idx = gep->indexOfElements;
      if (gep->getObjType->kind != LLVMTypeKind::Struct ||
          gep->getObjType->structName != slot.structInfo->structName ||
          idx.size() != 2 || idx[0] != 0) {
        continue;
      }
      const auto *field = std::get_if<Operand::Immediate>(&idx[1].operand);
      if (!field || field->getValue() < 0) {
        continue;
      }
      const auto index = static_cast<std::size_t>(field->getValue());
      if (index < slot.structInfo->fields.size()) {
        fieldPointers.try_emplace(gep->resultPtr.SSAName, base, index);
      }
    }
  }
}

void SROAOptimizer::rejectPointer(const Operand &operand) {
  const auto *ssa = std::get_if<Operand::SSA>(&operand.operand);
  if (!ssa) {
    return;
  }
  auto field = fieldPointers.find(ssa->SSAName);
  const auto &base =
      field == fieldPointers.end() ? ssa->SSAName : field->second.baseSSA;
  if (auto it = slots.find(base); it != slots.end()) {
    it->second.eligible = false;
  }
}

void SROAOptimizer::checkEligibility() {
  SROASlotChecker checker(this);
  function.accept(&checker);
}

SROAOptimizer::SROASlotChecker::SROASlotChecker(SROAOptimizer *optimizer)
    : owner(optimizer) {}

std::any SROAOptimizer::SROASlotChecker::visitPhiInst(PhiInst *inst) {
  for (const auto &[value, _] : inst->incoming) {
    owner->rejectPointer(value);
  }
  return {};
}

std::any SROAOptimizer::SROASlotChecker::visitStoreInst(StoreInst *inst) {
  // Rx preserves the access type for loads and stores through a slot.
  owner->rejectPointer(inst->storeValue);
  return {};
}

std::any SROAOptimizer::SROASlotChecker::visitICmpInst(ICmpInst *inst) {
  owner->rejectPointer(inst->leftChild);
  owner->rejectPointer(inst->rightChild);
  return {};
}

std::any SROAOptimizer::SROASlotChecker::visitCallInst(CallInst *inst) {
  for (const auto &[_, value] : inst->params) {
    owner->rejectPointer(value);
  }
  return {};
}

std::any SROAOptimizer::SROASlotChecker::visitGEPInst(GEPInst *inst) {
  // Reject unsupported projections, including further GEPs on field pointers.
  if (!owner->fieldPointers.contains(inst->resultPtr.SSAName)) {
    owner->rejectPointer(inst->initialPtr);
  }
  return {};
}

std::any
SROAOptimizer::SROASlotChecker::visitInsertValueInst(InsertValueInst *inst) {
  owner->rejectPointer(inst->newElementValue);
  return {};
}

std::any SROAOptimizer::SROASlotChecker::visitReturnInst(ReturnInst *inst) {
  if (inst->returnValue) {
    owner->rejectPointer(*inst->returnValue);
  }
  return {};
}
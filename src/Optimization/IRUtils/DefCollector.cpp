#include "DefCollector.hpp"
#include "IRGenerator.hpp"

const Operand::SSA *DefCollector::getDefinition(Instruction *inst) {
  auto result = inst->accept(this);
  return result.has_value() ? std::any_cast<Operand::SSA *>(result) : nullptr;
}
void DefCollector::updateDefBlock(const Operand::SSA &ssa, BasicBlock *block) {
  definitions.at(ssa.SSAName).block = block;
}

std::any DefCollector::visitPhiInst(PhiInst *inst) { return &inst->resultSSA; }

std::any DefCollector::visitAllocaInst(AllocaInst *inst) {
  return &inst->ptrSSA;
}

std::any DefCollector::visitLoadInst(LoadInst *inst) {
  return &inst->resultSSA;
}

std::any DefCollector::visitBinaryInst(BinaryInst *inst) {
  return &inst->resultPtr;
}

std::any DefCollector::visitICmpInst(ICmpInst *inst) {
  return &inst->resultPtr;
}

std::any DefCollector::visitCastInst(CastInst *inst) {
  return &inst->resultPtr;
}

std::any DefCollector::visitCallInst(CallInst *inst) {
  if (!inst->resultPtr)
    return {};
  return &*inst->resultPtr;
}

std::any DefCollector::visitGEPInst(GEPInst *inst) { return &inst->resultPtr; }

std::any DefCollector::visitInsertValueInst(InsertValueInst *inst) {
  return &inst->resultPtr;
}

std::any DefCollector::visitExtractValueInst(ExtractValueInst *inst) {
  return &inst->resultPtr;
}

std::any DefCollector::visitFunctionModule(FunctionModule *function) {
  definitions.clear();
  if (!function->entry)
    return {};
  for (const auto &[_, ssa] : function->paramTypes) {
    definitions.emplace(ssa.SSAName, DefInfo{function->entry, nullptr});
  }
  return IRBaseVisitor::visitFunctionModule(function);
}

std::any DefCollector::visitBasicBlock(BasicBlock *block) {
  for (const auto &phi : block->phis) {
    const auto *ssa = getDefinition(phi.get());
    definitions.emplace(ssa->SSAName, DefInfo{block, phi.get()});
  }
  for (const auto &inst : block->insts) {
    if (const auto *ssa = getDefinition(inst.get()))
      definitions.emplace(ssa->SSAName, DefInfo{block, inst.get()});
  }
  return {};
}

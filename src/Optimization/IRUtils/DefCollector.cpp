#include "DefCollector.hpp"
#include "IRGenerator.hpp"

const Operand::SSA *DefCollector::getDefinition(Instruction *inst) {
  auto result = inst->accept(this);
  return result.has_value() ? std::any_cast<Operand::SSA *>(result) : nullptr;
}

BasicBlock *DefCollector::getDefBlock(const Operand::SSA &ssa) const {
  auto it = defBlock.find(ssa.SSAName);
  return it == defBlock.end() ? nullptr : it->second;
}

void DefCollector::updateDefBlock(const Operand::SSA &ssa, BasicBlock *block) {
  defBlock.at(ssa.SSAName) = block;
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
  defBlock.clear();
  if (!function->entry)
    return {};
  for (const auto &[_, ssa] : function->paramTypes) {
    defBlock.emplace(ssa.SSAName, function->entry);
  }
  return IRBaseVisitor::visitFunctionModule(function);
}

std::any DefCollector::visitBasicBlock(BasicBlock *block) {
  for (const auto &phi : block->phis) {
    const auto *ssa = getDefinition(phi.get());
    defBlock.emplace(ssa->SSAName, block);
  }
  for (const auto &inst : block->insts) {
    if (const auto *ssa = getDefinition(inst.get()))
      defBlock.emplace(ssa->SSAName, block);
  }
  return {};
}

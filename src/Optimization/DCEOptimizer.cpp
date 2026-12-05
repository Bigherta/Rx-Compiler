#include "DCEOptimizer.hpp"
#include "IRGenerator.hpp"
#include <any>
#include <memory>
#include <optional>
#include <variant>
#include <vector>

void DeadCodeEliminator::removeUse(const auto &name) {
  if (--optimizer->useCount.at(name) != 0) {
    return;
  }
  auto definition = optimizer->instructionTable.find(name);
  if (definition == optimizer->instructionTable.end()) {
    return;
  }
  if (dynamic_cast<CallInst *>(definition->second)) {
    return;
  }
  optimizer->deadInsts.emplace(definition->second);
}

std::any DeadCodeEliminator::visitPhiInst(PhiInst *inst) {
  inst->isDead = true;
  for (auto &[operand, block] : inst->incoming) {
    if (std::holds_alternative<Operand::SSA>(operand.operand)) {
      const auto &name = std::get<Operand::SSA>(operand.operand).SSAName;
      removeUse(name);
    }
  }
  return {};
}
std::any DeadCodeEliminator::visitAllocaInst(AllocaInst *inst) {
  inst->isDead = true;
  return {};
}
std::any DeadCodeEliminator::visitLoadInst(LoadInst *inst) {
  inst->isDead = true;
  const auto &name = inst->ptrSSA.SSAName;
  removeUse(name);
  return {};
}
std::any DeadCodeEliminator::visitBinaryInst(BinaryInst *inst) {
  inst->isDead = true;
  if (std::holds_alternative<Operand::SSA>(inst->leftChild.operand)) {
    const auto &name = std::get<Operand::SSA>(inst->leftChild.operand).SSAName;
    removeUse(name);
  }
  if (std::holds_alternative<Operand::SSA>(inst->rightChild.operand)) {
    const auto &name = std::get<Operand::SSA>(inst->rightChild.operand).SSAName;
    removeUse(name);
  }
  return {};
}
std::any DeadCodeEliminator::visitICmpInst(ICmpInst *inst) {
  inst->isDead = true;
  if (std::holds_alternative<Operand::SSA>(inst->leftChild.operand)) {
    const auto &name = std::get<Operand::SSA>(inst->leftChild.operand).SSAName;
    removeUse(name);
  }
  if (std::holds_alternative<Operand::SSA>(inst->rightChild.operand)) {
    const auto &name = std::get<Operand::SSA>(inst->rightChild.operand).SSAName;
    removeUse(name);
  }
  return {};
}
std::any DeadCodeEliminator::visitCastInst(CastInst *inst) {
  inst->isDead = true;
  if (std::holds_alternative<Operand::SSA>(inst->castObj.operand)) {
    const auto &name = std::get<Operand::SSA>(inst->castObj.operand).SSAName;
    removeUse(name);
  }
  return {};
}
std::any DeadCodeEliminator::visitGEPInst(GEPInst *inst) {
  inst->isDead = true;
  {
    const auto &name = inst->initialPtr.SSAName;
    removeUse(name);
  }
  for (const auto &index : inst->indexOfElements) {
    if (std::holds_alternative<Operand::SSA>(index.operand)) {
      const auto &name = std::get<Operand::SSA>(index.operand).SSAName;
      removeUse(name);
    }
  }
  return {};
}
std::any DeadCodeEliminator::visitInsertvalueInst(InsertvalueInst *inst) {
  inst->isDead = true;
  {
    const auto &name = inst->aggregatePtr.SSAName;
    removeUse(name);
  }
  if (std::holds_alternative<Operand::SSA>(inst->newElementValue.operand)) {
    const auto &name =
        std::get<Operand::SSA>(inst->newElementValue.operand).SSAName;
    removeUse(name);
  }
  return {};
}
std::any DeadCodeEliminator::visitExtractvalueInst(ExtractvalueInst *inst) {
  inst->isDead = true;
  const auto &name = inst->aggregateValue.SSAName;
  removeUse(name);
  return {};
}

std::any DCEOptimizer::visitIRModules(IRModules *modules) {
  for (const auto &function : modules->functions) {
    function->accept(this);
  }
  return {};
}

std::any DCEOptimizer::visitFunctionModule(FunctionModule *module) {
  for (const auto &[blockName, basicBlock] : module->basicBlocks) {
    basicBlock->accept(this);
  }
  for (const auto &[name, inst] : instructionTable) {
    if (dynamic_cast<CallInst *>(inst)) {
      continue;
    }
    if (useCount.at(name) == 0) {
      deadInsts.emplace(inst);
    }
  }
  while (!deadInsts.empty()) {
    auto *deadInst = deadInsts.front();
    deadInsts.pop();
    deadInst->accept(&eliminator);
  }
  for (auto &[blockName, basicBlock] : module->basicBlocks) {
    std::vector<std::unique_ptr<PhiInst>> optimizedPhis;
    std::vector<std::unique_ptr<Instruction>> optimizedInsts;
    optimizedPhis.reserve(basicBlock->phis.size());
    optimizedInsts.reserve(basicBlock->insts.size());
    for (auto &&phi : basicBlock->phis) {
      if (!phi->isDead) {
        optimizedPhis.emplace_back(std::move(phi));
      }
    }
    for (auto &&inst : basicBlock->insts) {
      if (!inst->isDead) {
        if (auto *icmpInst = dynamic_cast<ICmpInst *>(inst.get())) {
          icmpInst->hasSingleUse =
              useCount.at(icmpInst->resultPtr.SSAName) == 1;
        }
        optimizedInsts.emplace_back(std::move(inst));
      }
    }
    basicBlock->phis = std::move(optimizedPhis);
    basicBlock->insts = std::move(optimizedInsts);
  }
  instructionTable.clear();
  useCount.clear();
  return {};
}

std::any DCEOptimizer::visitBasicBlock(BasicBlock *block) {
  for (const auto &phi : block->phis) {
    phi->accept(this);
  }
  for (const auto &inst : block->insts) {
    inst->accept(this);
  }
  block->terminator->accept(this);
  return {};
}

std::any DCEOptimizer::visitPhiInst(PhiInst *inst) {
  for (const auto &[operand, block] : inst->incoming) {
    if (std::holds_alternative<Operand::SSA>(operand.operand)) {
      const auto &name = std::get<Operand::SSA>(operand.operand).SSAName;
      ++useCount[name];
    }
  }
  instructionTable.emplace(inst->resultSSA.SSAName, inst);
  if (!useCount.contains(inst->resultSSA.SSAName)) {
    useCount.emplace(inst->resultSSA.SSAName, 0);
  }
  return {};
}

std::any DCEOptimizer::visitAllocaInst(AllocaInst *inst) {
  instructionTable.emplace(inst->ptrSSA.SSAName, inst);
  if (!useCount.contains(inst->ptrSSA.SSAName)) {
    useCount.emplace(inst->ptrSSA.SSAName, 0);
  }
  return {};
}

std::any DCEOptimizer::visitLoadInst(LoadInst *inst) {
  ++useCount[inst->ptrSSA.SSAName];
  instructionTable.emplace(inst->resultSSA.SSAName, inst);
  if (!useCount.contains(inst->resultSSA.SSAName)) {
    useCount.emplace(inst->resultSSA.SSAName, 0);
  }
  return {};
}

std::any DCEOptimizer::visitStoreInst(StoreInst *inst) {
  if (std::holds_alternative<Operand::SSA>(inst->storeValue.operand)) {
    const auto &name = std::get<Operand::SSA>(inst->storeValue.operand).SSAName;
    ++useCount[name];
  }
  ++useCount[inst->ptrSSA.SSAName];
  return {};
}

std::any DCEOptimizer::visitBinaryInst(BinaryInst *inst) {
  if (std::holds_alternative<Operand::SSA>(inst->leftChild.operand)) {
    const auto &name = std::get<Operand::SSA>(inst->leftChild.operand).SSAName;
    ++useCount[name];
  }
  if (std::holds_alternative<Operand::SSA>(inst->rightChild.operand)) {
    const auto &name = std::get<Operand::SSA>(inst->rightChild.operand).SSAName;
    ++useCount[name];
  }
  instructionTable.emplace(inst->resultPtr.SSAName, inst);
  if (!useCount.contains(inst->resultPtr.SSAName)) {
    useCount.emplace(inst->resultPtr.SSAName, 0);
  }
  return {};
}

std::any DCEOptimizer::visitICmpInst(ICmpInst *inst) {
  if (std::holds_alternative<Operand::SSA>(inst->leftChild.operand)) {
    const auto &name = std::get<Operand::SSA>(inst->leftChild.operand).SSAName;
    ++useCount[name];
  }
  if (std::holds_alternative<Operand::SSA>(inst->rightChild.operand)) {
    const auto &name = std::get<Operand::SSA>(inst->rightChild.operand).SSAName;
    ++useCount[name];
  }
  instructionTable.emplace(inst->resultPtr.SSAName, inst);
  if (!useCount.contains(inst->resultPtr.SSAName)) {
    useCount.emplace(inst->resultPtr.SSAName, 0);
  }
  return {};
}

std::any DCEOptimizer::visitCastInst(CastInst *inst) {
  if (std::holds_alternative<Operand::SSA>(inst->castObj.operand)) {
    const auto &name = std::get<Operand::SSA>(inst->castObj.operand).SSAName;
    ++useCount[name];
  }
  instructionTable.emplace(inst->resultPtr.SSAName, inst);
  if (!useCount.contains(inst->resultPtr.SSAName)) {
    useCount.emplace(inst->resultPtr.SSAName, 0);
  }
  return {};
}

std::any DCEOptimizer::visitCallInst(CallInst *inst) {
  for (const auto &[type, param] : inst->params) {
    if (std::holds_alternative<Operand::SSA>(param.operand)) {
      const auto &name = std::get<Operand::SSA>(param.operand).SSAName;
      ++useCount[name];
    }
  }
  if (inst->resultPtr) {
    instructionTable.emplace(inst->resultPtr->SSAName, inst);
    if (!useCount.contains(inst->resultPtr->SSAName)) {
      useCount.emplace(inst->resultPtr->SSAName, 0);
    }
  }
  return {};
}

std::any DCEOptimizer::visitGEPInst(GEPInst *inst) {
  ++useCount[inst->initialPtr.SSAName];
  for (const auto &index : inst->indexOfElements) {
    if (std::holds_alternative<Operand::SSA>(index.operand)) {
      const auto &name = std::get<Operand::SSA>(index.operand).SSAName;
      ++useCount[name];
    }
  }
  instructionTable.emplace(inst->resultPtr.SSAName, inst);
  if (!useCount.contains(inst->resultPtr.SSAName)) {
    useCount.emplace(inst->resultPtr.SSAName, 0);
  }
  return {};
}

std::any DCEOptimizer::visitInsertvalueInst(InsertvalueInst *inst) {
  if (std::holds_alternative<Operand::SSA>(inst->newElementValue.operand)) {
    const auto &name =
        std::get<Operand::SSA>(inst->newElementValue.operand).SSAName;
    ++useCount[name];
  }
  ++useCount[inst->aggregatePtr.SSAName];
  instructionTable.emplace(inst->resultPtr.SSAName, inst);
  if (!useCount.contains(inst->resultPtr.SSAName)) {
    useCount.emplace(inst->resultPtr.SSAName, 0);
  }
  return {};
}

std::any DCEOptimizer::visitExtractvalueInst(ExtractvalueInst *inst) {
  ++useCount[inst->aggregateValue.SSAName];
  instructionTable.emplace(inst->resultPtr.SSAName, inst);
  if (!useCount.contains(inst->resultPtr.SSAName)) {
    useCount.emplace(inst->resultPtr.SSAName, 0);
  }
  return {};
}

std::any DCEOptimizer::visitCondInst(CondInst *inst) {
  if (std::holds_alternative<Operand::SSA>(inst->cond.operand)) {
    const auto &name = std::get<Operand::SSA>(inst->cond.operand).SSAName;
    ++useCount[name];
  }
  return {};
}

std::any DCEOptimizer::visitReturnInst(ReturnInst *inst) {
  if (inst->returnValue) {
    if (std::holds_alternative<Operand::SSA>(inst->returnValue->operand)) {
      const auto &name =
          std::get<Operand::SSA>(inst->returnValue->operand).SSAName;
      ++useCount[name];
    }
  }
  return {};
}

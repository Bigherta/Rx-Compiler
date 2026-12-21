#include "SSAReplacer.hpp"
#include <variant>

bool SSAReplacer::resolveReplacement(
    Operand &operand, std::unordered_map<std::string, Operand> &replacements) {
  const auto *root = &operand;
  while (const auto *ssa = std::get_if<Operand::SSA>(&root->operand)) {
    const auto next = replacements.find(ssa->SSAName);
    if (next == replacements.end()) {
      break;
    }
    root = &next->second;
  }
  auto *current = &operand;
  while (current != root) {
    const auto &name = std::get<Operand::SSA>(current->operand).SSAName;
    auto *next = &replacements.at(name);
    *current = *root;
    current = next;
  }
  return root != &operand;
}

std::any SSAReplacer::visitOperand(Operand *operand) {
  didChange |= resolveReplacement(*operand, replacements);
  return {};
}

void SSAReplacer::replaceSSA(Operand::SSA &use) {
  auto it = replacements.find(use.SSAName);
  if (it == replacements.end()) {
    return;
  }
  resolveReplacement(it->second, replacements);
  // Pointer and aggregate fields can only hold an SSA name.
  if (const auto *ssa = std::get_if<Operand::SSA>(&it->second.operand)) {
    use = *ssa;
    didChange = true;
  }
}

std::any SSAReplacer::visitPhiInst(PhiInst *inst) {
  for (auto &[value, predecessor] : inst->incoming) {
    value.accept(this);
  }
  return {};
}

std::any SSAReplacer::visitBinaryInst(BinaryInst *inst) {
  inst->leftChild.accept(this);
  inst->rightChild.accept(this);
  return {};
}

std::any SSAReplacer::visitICmpInst(ICmpInst *inst) {
  inst->leftChild.accept(this);
  inst->rightChild.accept(this);
  return {};
}

std::any SSAReplacer::visitCastInst(CastInst *inst) {
  inst->castObj.accept(this);
  return {};
}

std::any SSAReplacer::visitCallInst(CallInst *inst) {
  for (auto &[type, argument] : inst->params) {
    argument.accept(this);
  }
  return {};
}

std::any SSAReplacer::visitLoadInst(LoadInst *inst) {
  replaceSSA(inst->ptrSSA);
  return {};
}

std::any SSAReplacer::visitStoreInst(StoreInst *inst) {
  replaceSSA(inst->ptrSSA);
  inst->storeValue.accept(this);
  return {};
}

std::any SSAReplacer::visitGEPInst(GEPInst *inst) {
  replaceSSA(inst->initialPtr);
  for (auto &index : inst->indexOfElements) {
    index.accept(this);
  }
  return {};
}

std::any SSAReplacer::visitInsertValueInst(InsertValueInst *inst) {
  replaceSSA(inst->aggregatePtr);
  inst->newElementValue.accept(this);
  return {};
}

std::any SSAReplacer::visitExtractValueInst(ExtractValueInst *inst) {
  replaceSSA(inst->aggregateValue);
  return {};
}

std::any SSAReplacer::visitCondBrInst(CondBrInst *inst) {
  inst->cond.accept(this);
  return {};
}

std::any SSAReplacer::visitReturnInst(ReturnInst *inst) {
  if (inst->returnValue) {
    inst->returnValue->accept(this);
  }
  return {};
}

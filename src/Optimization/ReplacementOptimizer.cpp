#include "ReplacementOptimizer.hpp"
#include "IRGenerator.hpp"
#include <any>
#include <bit>
#include <cstdint>
#include <memory>
#include <utility>
#include <variant>

bool ReplacementOptimizer::canBeReplaced(Operand &operand) {
  return std::any_cast<bool>(visitOperand(&operand));
}

void ReplacementOptimizer::replace(Operand &operand) {
  resolveReplacement(operand, replaceMap);
  stateChanged.set();
}

bool ReplacementOptimizer::isConstant(Operand &operand) {
  return std::holds_alternative<Operand::Immediate>(operand.operand);
}

void ReplacementOptimizer::registerReplaceMap(const std::string &ssaName,
                                              Operand operand) {
  if (replaceMap.contains(ssaName)) {
    return;
  }
  resolveReplacement(operand, replaceMap);
  if (const auto *ssa = std::get_if<Operand::SSA>(&operand.operand);
      ssa && ssa->SSAName == ssaName) {
    return;
  }
  replaceMap.emplace(ssaName, std::move(operand));
}

std::any ReplacementOptimizer::visitFunctionModule(FunctionModule *module) {
  auto originSize = replaceMap.size();
  for (auto &[blockName, basicBlock] : module->basicBlocks) {
    for (auto &inst : basicBlock->insts) {
      if (auto *castInst = dynamic_cast<CastInst *>(inst.get())) {
        if (castInst->opKind == CastOperator::ZExt &&
            castInst->fromType->kind == llvmTypeKind::I1 &&
            castInst->toType->kind == llvmTypeKind::I8) {
          zextDefs.emplace(castInst->resultPtr.SSAName, castInst);
        }
      }
    }
  }
  do {
    originSize = replaceMap.size();
    stateChanged.reset();
    IRBaseVisitor::visitFunctionModule(module);
    // Visit phi nodes after processing all other instructions in every block.
    for (auto &[blockName, basicBlock] : module->basicBlocks) {
      for (auto &phi : basicBlock->phis) {
        phi->accept(this);
      }
    }
  } while (stateChanged.test(0) || originSize != replaceMap.size());
  replaceMap.clear();
  zextDefs.clear();
  return {};
}

std::any ReplacementOptimizer::visitBasicBlock(BasicBlock *block) {
  for (auto &inst : block->insts) {
    inst->accept(this);
  }
  block->terminator->accept(this);
  if (auto *condInst = dynamic_cast<CondInst *>(block->terminator.get());
      condInst &&
      std::holds_alternative<Operand::Immediate>(condInst->cond.operand)) {
    auto condValue =
        std::get<Operand::Immediate>(condInst->cond.operand).getValue();
    if (condValue) {
      block->terminator = std::make_unique<BrInst>(condInst->trueTarget);
    } else {
      block->terminator = std::make_unique<BrInst>(condInst->falseTarget);
    }
  }
  if (auto *condInst = dynamic_cast<CondInst *>(block->terminator.get());
      condInst && condInst->falseTarget == condInst->trueTarget) {
    block->terminator = std::make_unique<BrInst>(condInst->trueTarget);
  }
  return {};
}

std::any ReplacementOptimizer::visitOperand(Operand *operand) {
  if (std::holds_alternative<Operand::SSA>(operand->operand)) {
    const auto &SSAName = std::get<Operand::SSA>(operand->operand).SSAName;
    if (replaceMap.contains(SSAName)) {
      return true;
    }
  }
  return false;
}

void ReplacementOptimizer::resolveReplacement(
    Operand &operand, std::unordered_map<std::string, Operand> &replaceMap) {
  const auto *root = &operand;
  while (const auto *ssa = std::get_if<Operand::SSA>(&root->operand)) {
    const auto next = replaceMap.find(ssa->SSAName);
    if (next == replaceMap.end()) {
      break;
    }
    root = &next->second;
  }
  auto *current = &operand;
  while (current != root) {
    const auto &name = std::get<Operand::SSA>(current->operand).SSAName;
    auto *next = &replaceMap.at(name);
    *current = *root;
    current = next;
  }
}

std::any ReplacementOptimizer::visitBinaryInst(BinaryInst *inst) {
  if (canBeReplaced(inst->leftChild)) {
    replace(inst->leftChild);
  }
  if (canBeReplaced(inst->rightChild)) {
    replace(inst->rightChild);
  }
  auto algebraicSimplification = [&](auto expected,
                                     const Operand &leftReplacement,
                                     const Operand &rightReplacement) {
    if (isConstant(inst->leftChild)) {
      const auto &leftImmediate =
          std::get<Operand::Immediate>(inst->leftChild.operand);
      if (leftImmediate.getValue() == expected) {
        registerReplaceMap(inst->resultPtr.SSAName, leftReplacement);
      }
    }
    if (isConstant(inst->rightChild)) {
      const auto &rightImmediate =
          std::get<Operand::Immediate>(inst->rightChild.operand);
      if (rightImmediate.getValue() == expected) {
        registerReplaceMap(inst->resultPtr.SSAName, rightReplacement);
      }
    }
  };

  auto asymmetricalAlgebraicSimplification = [&](auto expected,
                                                 const Operand &operand) {
    if (isConstant(inst->rightChild)) {
      const auto &rightImmediate =
          std::get<Operand::Immediate>(inst->rightChild.operand);
      if (rightImmediate.getValue() == expected) {
        registerReplaceMap(inst->resultPtr.SSAName, operand);
      }
    }
  };
  switch (inst->opKind) {
  case BinaryIntergerOperator::Add: {
    algebraicSimplification(0, inst->rightChild, inst->leftChild);
    break;
  }
  case BinaryIntergerOperator::Sub: {
    asymmetricalAlgebraicSimplification(0, inst->leftChild);
    break;
  }
  case BinaryIntergerOperator::Mul: {
    algebraicSimplification(0, 0, 0);
    algebraicSimplification(1, inst->rightChild, inst->leftChild);
    algebraicSimplification(1, inst->leftChild, inst->rightChild);
    if (isConstant(inst->rightChild)) {
      const auto &rightImmediate =
          std::get<Operand::Immediate>(inst->rightChild.operand);
      std::uint32_t multiplier = rightImmediate.getValue();
      if (std::has_single_bit(multiplier)) {
        auto shift = std::countr_zero(multiplier);
        inst->opKind = BinaryIntergerOperator::Shl;
        inst->rightChild = shift;
        break;
      }
    }
    if (isConstant(inst->leftChild)) {
      const auto &leftImmediate =
          std::get<Operand::Immediate>(inst->leftChild.operand);
      std::uint32_t multiplier = leftImmediate.getValue();
      if (std::has_single_bit(multiplier)) {
        auto shift = std::countr_zero(multiplier);
        inst->opKind = BinaryIntergerOperator::Shl;
        inst->leftChild = inst->rightChild;
        inst->rightChild = shift;
      }
    }
    break;
  }
  case BinaryIntergerOperator::UDiv: {
    asymmetricalAlgebraicSimplification(1, inst->leftChild);
    if (isConstant(inst->rightChild)) {
      const auto &rightImmediate =
          std::get<Operand::Immediate>(inst->rightChild.operand);
      std::uint32_t divisor = rightImmediate.getValue();
      if (std::has_single_bit(divisor)) {
        auto shift = std::countr_zero(divisor);
        inst->opKind = BinaryIntergerOperator::LShr;
        inst->rightChild = shift;
      }
    }
    break;
  }
  case BinaryIntergerOperator::SDiv: {
    asymmetricalAlgebraicSimplification(1, inst->leftChild);
    break;
  }
  case BinaryIntergerOperator::URem: {
    asymmetricalAlgebraicSimplification(1, 0);
    if (isConstant(inst->rightChild)) {
      const auto &rightImmediate =
          std::get<Operand::Immediate>(inst->rightChild.operand);
      std::uint32_t divisor = rightImmediate.getValue();
      if (std::has_single_bit(divisor)) {
        auto mask = divisor - 1u;
        inst->opKind = BinaryIntergerOperator::And;
        inst->rightChild = mask;
      }
    }
    break;
  }
  case BinaryIntergerOperator::SRem: {
    asymmetricalAlgebraicSimplification(1, 0);
    break;
  }
  case BinaryIntergerOperator::Shl: {
    asymmetricalAlgebraicSimplification(0, inst->leftChild);
    break;
  }
  case BinaryIntergerOperator::LShr: {
    asymmetricalAlgebraicSimplification(0, inst->leftChild);
    break;
  }

  case BinaryIntergerOperator::AShr: {
    asymmetricalAlgebraicSimplification(0, inst->leftChild);
    break;
  }
  case BinaryIntergerOperator::And: {
    algebraicSimplification(0, 0, 0);
    break;
  }
  case BinaryIntergerOperator::Or: {
    algebraicSimplification(0, inst->rightChild, inst->leftChild);
    break;
  }
  case BinaryIntergerOperator::Xor: {
    algebraicSimplification(0, inst->rightChild, inst->leftChild);
    break;
  }
  }
  if (isConstant(inst->leftChild) && isConstant(inst->rightChild)) {
    const auto &leftImmediate =
        std::get<Operand::Immediate>(inst->leftChild.operand);
    const auto &rightImmediate =
        std::get<Operand::Immediate>(inst->rightChild.operand);
    switch (inst->opKind) {
    case BinaryIntergerOperator::Add: {
      registerReplaceMap(inst->resultPtr.SSAName,
                         static_cast<uint32_t>(leftImmediate.getValue()) +
                             static_cast<uint32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntergerOperator::Sub: {
      registerReplaceMap(inst->resultPtr.SSAName,
                         static_cast<uint32_t>(leftImmediate.getValue()) -
                             static_cast<uint32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntergerOperator::Mul: {
      registerReplaceMap(inst->resultPtr.SSAName,
                         static_cast<uint32_t>(leftImmediate.getValue()) *
                             static_cast<uint32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntergerOperator::UDiv: {
      registerReplaceMap(inst->resultPtr.SSAName,
                         static_cast<uint32_t>(leftImmediate.getValue()) /
                             static_cast<uint32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntergerOperator::SDiv: {
      registerReplaceMap(inst->resultPtr.SSAName,
                         static_cast<int32_t>(leftImmediate.getValue()) /
                             static_cast<int32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntergerOperator::URem: {
      registerReplaceMap(inst->resultPtr.SSAName,
                         static_cast<uint32_t>(leftImmediate.getValue()) %
                             static_cast<uint32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntergerOperator::SRem: {
      registerReplaceMap(inst->resultPtr.SSAName,
                         static_cast<int32_t>(leftImmediate.getValue()) %
                             static_cast<int32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntergerOperator::Shl: {
      registerReplaceMap(
          inst->resultPtr.SSAName,
          static_cast<uint32_t>(leftImmediate.getValue())
              << static_cast<uint32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntergerOperator::LShr: {
      registerReplaceMap(inst->resultPtr.SSAName,
                         static_cast<uint32_t>(leftImmediate.getValue()) >>
                             static_cast<uint32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntergerOperator::AShr: {
      registerReplaceMap(inst->resultPtr.SSAName,
                         static_cast<int32_t>(leftImmediate.getValue()) >>
                             static_cast<uint32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntergerOperator::And: {
      registerReplaceMap(inst->resultPtr.SSAName,
                         leftImmediate.getValue() & rightImmediate.getValue());
      return {};
    }
    case BinaryIntergerOperator::Or: {
      registerReplaceMap(inst->resultPtr.SSAName,
                         leftImmediate.getValue() | rightImmediate.getValue());
      return {};
    }
    case BinaryIntergerOperator::Xor: {
      registerReplaceMap(inst->resultPtr.SSAName,
                         leftImmediate.getValue() ^ rightImmediate.getValue());
      return {};
    }
    }
  }
  return {};
}
std::any ReplacementOptimizer::visitICmpInst(ICmpInst *inst) {
  if (canBeReplaced(inst->leftChild)) {
    replace(inst->leftChild);
  }
  if (canBeReplaced(inst->rightChild)) {
    replace(inst->rightChild);
  }
  if (isConstant(inst->leftChild) && isConstant(inst->rightChild)) {
    const auto &leftImmediate =
        std::get<Operand::Immediate>(inst->leftChild.operand);
    const auto &rightImmediate =
        std::get<Operand::Immediate>(inst->rightChild.operand);
    const auto leftValue = leftImmediate.getValue();
    const auto rightValue = rightImmediate.getValue();
    bool comparisonResult = false;
    switch (inst->opKind) {
    case ICmpOperator::Eq:
      comparisonResult = leftValue == rightValue;
      break;
    case ICmpOperator::Ne:
      comparisonResult = leftValue != rightValue;
      break;
    case ICmpOperator::Ugt:
      comparisonResult =
          static_cast<uint32_t>(leftValue) > static_cast<uint32_t>(rightValue);
      break;
    case ICmpOperator::Uge:
      comparisonResult =
          static_cast<uint32_t>(leftValue) >= static_cast<uint32_t>(rightValue);
      break;
    case ICmpOperator::Ult:
      comparisonResult =
          static_cast<uint32_t>(leftValue) < static_cast<uint32_t>(rightValue);
      break;
    case ICmpOperator::Ule:
      comparisonResult =
          static_cast<uint32_t>(leftValue) <= static_cast<uint32_t>(rightValue);
      break;
    case ICmpOperator::Sgt:
      comparisonResult =
          static_cast<int32_t>(leftValue) > static_cast<int32_t>(rightValue);
      break;
    case ICmpOperator::Sge:
      comparisonResult =
          static_cast<int32_t>(leftValue) >= static_cast<int32_t>(rightValue);
      break;
    case ICmpOperator::Slt:
      comparisonResult =
          static_cast<int32_t>(leftValue) < static_cast<int32_t>(rightValue);
      break;
    case ICmpOperator::Sle:
      comparisonResult =
          static_cast<int32_t>(leftValue) <= static_cast<int32_t>(rightValue);
      break;
    }
    registerReplaceMap(inst->resultPtr.SSAName, comparisonResult);
  }
  if (inst->opKind != ICmpOperator::Ne) {
    return {};
  }
  if (auto *ssa = std::get_if<Operand::SSA>(&inst->leftChild.operand)) {
    if (auto *immediate =
            std::get_if<Operand::Immediate>(&inst->rightChild.operand);
        immediate && immediate->getValue() == 0) {
      if (auto def = zextDefs.find(ssa->SSAName); def != zextDefs.end()) {
        registerReplaceMap(inst->resultPtr.SSAName, def->second->castObj);
      }
    }
  }
  if (auto *ssa = std::get_if<Operand::SSA>(&inst->rightChild.operand)) {
    if (auto *immediate =
            std::get_if<Operand::Immediate>(&inst->leftChild.operand);
        immediate && immediate->getValue() == 0) {
      if (auto def = zextDefs.find(ssa->SSAName); def != zextDefs.end()) {
        registerReplaceMap(inst->resultPtr.SSAName, def->second->castObj);
      }
    }
  }
  return {};
}
std::any ReplacementOptimizer::visitCastInst(CastInst *inst) {
  if (canBeReplaced(inst->castObj)) {
    replace(inst->castObj);
  }
  if (isConstant(inst->castObj)) {
    const auto &immediate = std::get<Operand::Immediate>(inst->castObj.operand);
    switch (inst->opKind) {
    case CastOperator::Trunc: {
      if (inst->toType->kind == llvmTypeKind::I8) {
        registerReplaceMap(inst->resultPtr.SSAName, immediate.getValue() & 255);
      } else {
        registerReplaceMap(inst->resultPtr.SSAName, immediate.getValue() & 1);
      }
      break;
    }
    case CastOperator::ZExt: {
      registerReplaceMap(inst->resultPtr.SSAName,
                         static_cast<uint32_t>(immediate.getValue()));
      break;
    }
    }
  }
  if (auto *ssa = std::get_if<Operand::SSA>(&inst->castObj.operand);
      ssa && inst->opKind == CastOperator::Trunc) {
    if (auto def = zextDefs.find(ssa->SSAName); def != zextDefs.end()) {
      registerReplaceMap(inst->resultPtr.SSAName, def->second->castObj);
    }
  }
  return {};
}

std::any ReplacementOptimizer::visitReturnInst(ReturnInst *inst) {
  if (inst->returnValue && canBeReplaced(inst->returnValue.value())) {
    replace(*inst->returnValue);
  }
  return {};
}

std::any ReplacementOptimizer::visitCallInst(CallInst *inst) {
  for (auto &[type, param] : inst->params) {
    if (canBeReplaced(param)) {
      replace(param);
    }
  }
  return {};
}

std::any ReplacementOptimizer::visitStoreInst(StoreInst *inst) {
  if (canBeReplaced(inst->storeValue)) {
    replace(inst->storeValue);
  }
  return {};
}

std::any ReplacementOptimizer::visitCondInst(CondInst *inst) {
  if (canBeReplaced(inst->cond)) {
    replace(inst->cond);
  }
  return {};
}

std::any ReplacementOptimizer::visitGEPInst(GEPInst *inst) {
  for (auto &index : inst->indexOfElements) {
    if (canBeReplaced(index)) {
      replace(index);
    }
  }
  return {};
}

std::any ReplacementOptimizer::visitInsertvalueInst(InsertvalueInst *inst) {
  if (canBeReplaced(inst->newElementValue)) {
    replace(inst->newElementValue);
  }
  return {};
}

std::any ReplacementOptimizer::visitPhiInst(PhiInst *inst) {
  for (auto &[value, block] : inst->incoming) {
    if (canBeReplaced(value)) {
      replace(value);
    }
  }
  if (!inst->incoming.empty()) {
    const auto &firstElement = inst->incoming.front().first;
    bool isEqual = true;
    for (auto &[value, block] : inst->incoming) {
      if (value != firstElement) {
        isEqual = false;
        break;
      }
    }
    if (isEqual) {
      registerReplaceMap(inst->resultSSA.SSAName, firstElement);
    }
  }
  return {};
}

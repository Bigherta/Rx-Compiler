#include "ReplaceOptimizer.hpp"
#include "IRGenerator.hpp"
#include "SSAReplacer.hpp"
#include <any>
#include <bit>
#include <cstdint>
#include <memory>
#include <utility>
#include <variant>

bool ReplaceOptimizer::isConstant(Operand &operand) {
  return std::holds_alternative<Operand::Immediate>(operand.operand);
}

void ReplaceOptimizer::registerReplaceMap(const std::string &ssaName,
                                          Operand operand) {
  if (replaceMap.contains(ssaName)) {
    return;
  }
  SSAReplacer::resolveReplacement(operand, replaceMap);
  if (const auto *ssa = std::get_if<Operand::SSA>(&operand.operand);
      ssa && ssa->SSAName == ssaName) {
    return;
  }
  replaceMap.emplace(ssaName, std::move(operand));
}

std::any ReplaceOptimizer::visitFunctionModule(FunctionModule *module) {
  for (auto &[blockName, basicBlock] : module->basicBlocks) {
    for (auto &inst : basicBlock->insts) {
      if (auto *castInst = dynamic_cast<CastInst *>(inst.get())) {
        if (castInst->opKind == CastOperator::ZExt &&
            castInst->fromType->kind == LLVMTypeKind::I1 &&
            castInst->toType->kind == LLVMTypeKind::I8) {
          zextDefs.emplace(castInst->resultPtr.SSAName, castInst);
        }
      }
    }
  }
  while (true) {
    const auto originSize = replaceMap.size();
    SSAReplacer replacer(replaceMap);
    for (auto &[blockName, basicBlock] : module->basicBlocks) {
      simplifyBlock(basicBlock.get(), replacer);
    }
    // Visit phi nodes after processing all other instructions in every block.
    for (auto &[blockName, basicBlock] : module->basicBlocks) {
      for (auto &phi : basicBlock->phis) {
        phi->accept(&replacer);
        phi->accept(this);
      }
    }
    if (!replacer.changed() && originSize == replaceMap.size()) {
      break;
    }
  }
  replaceMap.clear();
  zextDefs.clear();
  return {};
}

void ReplaceOptimizer::simplifyBlock(BasicBlock *block, SSAReplacer &replacer) {
  for (auto &inst : block->insts) {
    inst->accept(&replacer);
    inst->accept(this);
  }
  block->terminator->accept(&replacer);
  if (auto *condInst = dynamic_cast<CondBrInst *>(block->terminator.get());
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
  if (auto *condInst = dynamic_cast<CondBrInst *>(block->terminator.get());
      condInst && condInst->falseTarget == condInst->trueTarget) {
    block->terminator = std::make_unique<BrInst>(condInst->trueTarget);
  }
}

std::any ReplaceOptimizer::visitBinaryInst(BinaryInst *inst) {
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
  case BinaryIntegerOperator::Add: {
    algebraicSimplification(0, inst->rightChild, inst->leftChild);
    break;
  }
  case BinaryIntegerOperator::Sub: {
    asymmetricalAlgebraicSimplification(0, inst->leftChild);
    break;
  }
  case BinaryIntegerOperator::Mul: {
    algebraicSimplification(0, 0, 0);
    algebraicSimplification(1, inst->rightChild, inst->leftChild);
    algebraicSimplification(1, inst->leftChild, inst->rightChild);
    if (isConstant(inst->rightChild)) {
      const auto &rightImmediate =
          std::get<Operand::Immediate>(inst->rightChild.operand);
      std::uint32_t multiplier = rightImmediate.getValue();
      if (std::has_single_bit(multiplier)) {
        auto shift = std::countr_zero(multiplier);
        inst->opKind = BinaryIntegerOperator::Shl;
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
        inst->opKind = BinaryIntegerOperator::Shl;
        inst->leftChild = inst->rightChild;
        inst->rightChild = shift;
      }
    }
    break;
  }
  case BinaryIntegerOperator::UDiv: {
    asymmetricalAlgebraicSimplification(1, inst->leftChild);
    if (isConstant(inst->rightChild)) {
      const auto &rightImmediate =
          std::get<Operand::Immediate>(inst->rightChild.operand);
      std::uint32_t divisor = rightImmediate.getValue();
      if (std::has_single_bit(divisor)) {
        auto shift = std::countr_zero(divisor);
        inst->opKind = BinaryIntegerOperator::LShr;
        inst->rightChild = shift;
      }
    }
    break;
  }
  case BinaryIntegerOperator::SDiv: {
    asymmetricalAlgebraicSimplification(1, inst->leftChild);
    break;
  }
  case BinaryIntegerOperator::URem: {
    asymmetricalAlgebraicSimplification(1, 0);
    if (isConstant(inst->rightChild)) {
      const auto &rightImmediate =
          std::get<Operand::Immediate>(inst->rightChild.operand);
      std::uint32_t divisor = rightImmediate.getValue();
      if (std::has_single_bit(divisor)) {
        auto mask = divisor - 1u;
        inst->opKind = BinaryIntegerOperator::And;
        inst->rightChild = mask;
      }
    }
    break;
  }
  case BinaryIntegerOperator::SRem: {
    asymmetricalAlgebraicSimplification(1, 0);
    break;
  }
  case BinaryIntegerOperator::Shl: {
    asymmetricalAlgebraicSimplification(0, inst->leftChild);
    break;
  }
  case BinaryIntegerOperator::LShr: {
    asymmetricalAlgebraicSimplification(0, inst->leftChild);
    break;
  }

  case BinaryIntegerOperator::AShr: {
    asymmetricalAlgebraicSimplification(0, inst->leftChild);
    break;
  }
  case BinaryIntegerOperator::And: {
    algebraicSimplification(0, 0, 0);
    break;
  }
  case BinaryIntegerOperator::Or: {
    algebraicSimplification(0, inst->rightChild, inst->leftChild);
    break;
  }
  case BinaryIntegerOperator::Xor: {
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
    case BinaryIntegerOperator::Add: {
      registerReplaceMap(inst->resultPtr.SSAName,
                         static_cast<uint32_t>(leftImmediate.getValue()) +
                             static_cast<uint32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntegerOperator::Sub: {
      registerReplaceMap(inst->resultPtr.SSAName,
                         static_cast<uint32_t>(leftImmediate.getValue()) -
                             static_cast<uint32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntegerOperator::Mul: {
      registerReplaceMap(inst->resultPtr.SSAName,
                         static_cast<uint32_t>(leftImmediate.getValue()) *
                             static_cast<uint32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntegerOperator::UDiv: {
      registerReplaceMap(inst->resultPtr.SSAName,
                         static_cast<uint32_t>(leftImmediate.getValue()) /
                             static_cast<uint32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntegerOperator::SDiv: {
      registerReplaceMap(inst->resultPtr.SSAName,
                         static_cast<int32_t>(leftImmediate.getValue()) /
                             static_cast<int32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntegerOperator::URem: {
      registerReplaceMap(inst->resultPtr.SSAName,
                         static_cast<uint32_t>(leftImmediate.getValue()) %
                             static_cast<uint32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntegerOperator::SRem: {
      registerReplaceMap(inst->resultPtr.SSAName,
                         static_cast<int32_t>(leftImmediate.getValue()) %
                             static_cast<int32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntegerOperator::Shl: {
      registerReplaceMap(
          inst->resultPtr.SSAName,
          static_cast<uint32_t>(leftImmediate.getValue())
              << static_cast<uint32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntegerOperator::LShr: {
      registerReplaceMap(inst->resultPtr.SSAName,
                         static_cast<uint32_t>(leftImmediate.getValue()) >>
                             static_cast<uint32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntegerOperator::AShr: {
      registerReplaceMap(inst->resultPtr.SSAName,
                         static_cast<int32_t>(leftImmediate.getValue()) >>
                             static_cast<uint32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntegerOperator::And: {
      registerReplaceMap(inst->resultPtr.SSAName,
                         leftImmediate.getValue() & rightImmediate.getValue());
      return {};
    }
    case BinaryIntegerOperator::Or: {
      registerReplaceMap(inst->resultPtr.SSAName,
                         leftImmediate.getValue() | rightImmediate.getValue());
      return {};
    }
    case BinaryIntegerOperator::Xor: {
      registerReplaceMap(inst->resultPtr.SSAName,
                         leftImmediate.getValue() ^ rightImmediate.getValue());
      return {};
    }
    }
  }
  return {};
}
std::any ReplaceOptimizer::visitICmpInst(ICmpInst *inst) {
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
std::any ReplaceOptimizer::visitCastInst(CastInst *inst) {
  if (isConstant(inst->castObj)) {
    const auto &immediate = std::get<Operand::Immediate>(inst->castObj.operand);
    switch (inst->opKind) {
    case CastOperator::Trunc: {
      if (inst->toType->kind == LLVMTypeKind::I8) {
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

std::any ReplaceOptimizer::visitPhiInst(PhiInst *inst) {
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

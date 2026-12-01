#include "ConstantOptimizer.hpp"
#include "IRGenerator.hpp"
#include <cstdint>
#include <variant>

std::any ConstantOptimizer::visitIRModules(IRModules *modules) {
  for (auto &function : modules->functions) {
    function->accept(this);
  }
  return {};
}

std::any ConstantOptimizer::visitFunctionModule(FunctionModule *module) {
  for (auto &[blockName, basicBlock] : module->basicBlocks) {
    basicBlock->accept(this);
  }
  constantMap.clear();
  return {};
}

std::any ConstantOptimizer::visitBasicBlock(BasicBlock *block) {
  for (auto &inst : block->insts) {
    inst->accept(this);
  }
  return {};
}

std::any ConstantOptimizer::visitOperand(Operand *operand) {
  if (std::holds_alternative<Operand::SSA>(operand->operand)) {
    const auto &SSAName = std::get<Operand::SSA>(operand->operand).SSAName;
    if (constantMap.contains(SSAName)) {
      return true;
    }
  }
  return false;
}
std::any ConstantOptimizer::visitBinaryInst(BinaryInst *inst) {
  if (canBeFolded(inst->leftChild)) {
    replaceWithConstant(inst->leftChild);
  }
  if (canBeFolded(inst->rightChild)) {
    replaceWithConstant(inst->rightChild);
  }
  if (isConstant(inst->leftChild) && isConstant(inst->rightChild)) {
    const auto &leftImmediate =
        std::get<Operand::Immediate>(inst->leftChild.operand);
    const auto &rightImmediate =
        std::get<Operand::Immediate>(inst->rightChild.operand);
    switch (inst->opKind) {
    case BinaryIntergerOperator::Add: {
      registerConstantMap(inst->resultPtr.SSAName,
                          static_cast<uint32_t>(leftImmediate.getValue()) +
                              static_cast<uint32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntergerOperator::Sub: {
      registerConstantMap(inst->resultPtr.SSAName,
                          static_cast<uint32_t>(leftImmediate.getValue()) -
                              static_cast<uint32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntergerOperator::Mul: {
      registerConstantMap(inst->resultPtr.SSAName,
                          static_cast<uint32_t>(leftImmediate.getValue()) *
                              static_cast<uint32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntergerOperator::UDiv: {
      registerConstantMap(inst->resultPtr.SSAName,
                          static_cast<uint32_t>(leftImmediate.getValue()) /
                              static_cast<uint32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntergerOperator::SDiv: {
      registerConstantMap(inst->resultPtr.SSAName,
                          static_cast<int32_t>(leftImmediate.getValue()) /
                              static_cast<int32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntergerOperator::URem: {
      registerConstantMap(inst->resultPtr.SSAName,
                          static_cast<uint32_t>(leftImmediate.getValue()) %
                              static_cast<uint32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntergerOperator::SRem: {
      registerConstantMap(inst->resultPtr.SSAName,
                          static_cast<int32_t>(leftImmediate.getValue()) %
                              static_cast<int32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntergerOperator::Shl: {
      registerConstantMap(
          inst->resultPtr.SSAName,
          static_cast<uint32_t>(leftImmediate.getValue())
              << static_cast<uint32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntergerOperator::LShr: {
      registerConstantMap(inst->resultPtr.SSAName,
                          static_cast<uint32_t>(leftImmediate.getValue()) >>
                              static_cast<uint32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntergerOperator::AShr: {
      registerConstantMap(inst->resultPtr.SSAName,
                          static_cast<int32_t>(leftImmediate.getValue()) >>
                              static_cast<uint32_t>(rightImmediate.getValue()));
      return {};
    }
    case BinaryIntergerOperator::And: {
      registerConstantMap(inst->resultPtr.SSAName,
                          leftImmediate.getValue() & rightImmediate.getValue());
      return {};
    }
    case BinaryIntergerOperator::Or: {
      registerConstantMap(inst->resultPtr.SSAName,
                          leftImmediate.getValue() | rightImmediate.getValue());
      return {};
    }
    case BinaryIntergerOperator::Xor: {
      registerConstantMap(inst->resultPtr.SSAName,
                          leftImmediate.getValue() ^ rightImmediate.getValue());
      return {};
    }
    }
  }
  return {};
}
std::any ConstantOptimizer::visitICmpInst(ICmpInst *inst) {
  if (canBeFolded(inst->leftChild)) {
    replaceWithConstant(inst->leftChild);
  }
  if (canBeFolded(inst->rightChild)) {
    replaceWithConstant(inst->rightChild);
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
    registerConstantMap(inst->resultPtr.SSAName, comparisonResult);
  }
  return {};
}
std::any ConstantOptimizer::visitCastInst(CastInst *inst) {
  if (canBeFolded(inst->castObj)) {
    replaceWithConstant(inst->castObj);
  }
  if (isConstant(inst->castObj)) {
    const auto &immediate = std::get<Operand::Immediate>(inst->castObj.operand);
    switch (inst->opKind) {
    case CastOperator::Trunc: {
      if (inst->toType->kind == llvmTypeKind::I8) {
        registerConstantMap(inst->resultPtr.SSAName,
                            immediate.getValue() & 255);
      } else {
        registerConstantMap(inst->resultPtr.SSAName, immediate.getValue() & 1);
      }
      break;
    }
    case CastOperator::ZExt: {
      registerConstantMap(inst->resultPtr.SSAName,
                          static_cast<uint32_t>(immediate.getValue()));
      break;
    }
    }
  }
  return {};
}

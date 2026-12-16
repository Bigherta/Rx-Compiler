#include "CodeGenerator.hpp"
#include "Assemble.hpp"
#include "IRGenerator.hpp"
#include <bit>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <variant>

std::any CodeGenerator::visitFunctionModule(FunctionModule *module) {
  if (module->state != functionState::Defined) {
    return {};
  }
  module->accept(&manager);
  assemble->functions.emplace_back(
      std::make_unique<RV32IM_Function>(getAssemblyName(module->functionName)));
  auto &currentFunction = assemble->functions.back();
  if (auto size = manager.frameSize) {
    auto offset = -static_cast<int>(size);
    if (offset >= -2048 && offset <= 2047) {
      currentFunction->insts.emplace_back(std::make_unique<RV32IM_AddiInst>(
          Register::sp, offset, Register::sp));
    } else {
      currentFunction->insts.emplace_back(
          std::make_unique<RV32IM_LiInst>(Register::t2, offset));
      currentFunction->insts.emplace_back(std::make_unique<RV32IM_AddInst>(
          Register::sp, Register::t2, Register::sp));
    }
    if (module->hasCall) {
      storeWithOffset(currentFunction->insts, static_cast<int>(size) - 4,
                      Register::sp, Register::ra);
    }
  }
  for (auto i = 0; i < module->paramTypes.size(); ++i) {
    const auto &type = *module->paramTypes[i].first;
    const auto &param = module->paramTypes[i].second;
    switch (i) {
    case 0: {
      receiveParameter(currentFunction->insts, type, Register::a0, param);
      break;
    }
    case 1: {
      receiveParameter(currentFunction->insts, type, Register::a1, param);
      break;
    }
    case 2: {
      receiveParameter(currentFunction->insts, type, Register::a2, param);
      break;
    }
    case 3: {
      receiveParameter(currentFunction->insts, type, Register::a3, param);
      break;
    }
    case 4: {
      receiveParameter(currentFunction->insts, type, Register::a4, param);
      break;
    }
    case 5: {
      receiveParameter(currentFunction->insts, type, Register::a5, param);
      break;
    }
    case 6: {
      receiveParameter(currentFunction->insts, type, Register::a6, param);
      break;
    }
    case 7: {
      receiveParameter(currentFunction->insts, type, Register::a7, param);
      break;
    }
    default: {
      if (auto layout = manager.distributeLayout(type); layout.size) {
        loadWithOffset(currentFunction->insts,
                       manager.frameSize + ((i - 8) << 2), Register::t1,
                       Register::sp);
        receiveParameter(currentFunction->insts, type, Register::t1, param);
      }
      break;
    }
    }
  }
  module->entry->accept(this);
  for (const auto &[blockName, block] : module->basicBlocks) {
    if (block.get() != module->entry) {
      block->accept(this);
    }
  }
  manager.clear();
  return {};
}

std::any CodeGenerator::visitBasicBlock(BasicBlock *block) {
  phiSourceBlock = block;
  auto &function = assemble->functions.back();
  function->blocks.emplace_back(std::make_unique<RV32IM_BasicBlock>(
      generateBlockName(manager.currentFunction, block)));
  currentBlock = function->blocks.back().get();
  for (const auto &phi : block->phis) {
    phi->accept(this);
  }
  auto icmpIterator = manager.branchComparisonTable.find(block);
  for (const auto &inst : block->insts) {
    if (icmpIterator != manager.branchComparisonTable.end() &&
        icmpIterator->second == inst.get()) {
      continue;
    }
    inst->accept(this);
  }
  block->terminator->accept(this);
  return {};
}

std::any CodeGenerator::visitLoadInst(LoadInst *inst) {
  if (manager.stackOffsetMap.contains(inst->ptrSSA.SSAName)) {
    const auto &[ptrTag, ptrOffset] =
        manager.stackOffsetMap.at(inst->ptrSSA.SSAName);
    switch (ptrTag) {
    case stackTag::StackAddr: {
      if (inst->loadType->kind == llvmTypeKind::I32 ||
          inst->loadType->kind == llvmTypeKind::Ptr) {
        loadWithOffset(currentBlock->insts, ptrOffset, Register::t0,
                       Register::sp);
        storeResult(currentBlock->insts, inst->resultSSA, Register::t0);
      } else if (inst->loadType->kind == llvmTypeKind::I8) {
        loadWithOffset(currentBlock->insts, ptrOffset, Register::t0,
                       Register::sp, 1);
        storeResult(currentBlock->insts, inst->resultSSA, Register::t0);
      } else {
        auto size = getSizeOf(*inst->loadType);
        auto alignment = getAlignmentOf(*inst->loadType);
        const auto valueOffset = emitSSAOffset(inst->resultSSA);
        for (auto cursor = 0; cursor < size; cursor += alignment) {
          loadWithOffset(currentBlock->insts, ptrOffset + cursor, Register::t0,
                         Register::sp, alignment);
          storeWithOffset(currentBlock->insts, valueOffset + cursor,
                          Register::sp, Register::t0, alignment);
        }
      }
      break;
    }
    case stackTag::StoredValue: {
      loadWithOffset(currentBlock->insts, ptrOffset, Register::t1,
                     Register::sp);
      if (inst->loadType->kind == llvmTypeKind::I32 ||
          inst->loadType->kind == llvmTypeKind::Ptr) {
        loadWithOffset(currentBlock->insts, 0, Register::t0, Register::t1);
        storeResult(currentBlock->insts, inst->resultSSA, Register::t0);
      } else if (inst->loadType->kind == llvmTypeKind::I8) {
        loadWithOffset(currentBlock->insts, 0, Register::t0, Register::t1, 1);
        storeResult(currentBlock->insts, inst->resultSSA, Register::t0);
      } else {
        auto size = getSizeOf(*inst->loadType);
        auto alignment = getAlignmentOf(*inst->loadType);
        const auto valueOffset = emitSSAOffset(inst->resultSSA);
        for (auto cursor = 0; cursor < size; cursor += alignment) {
          loadWithOffset(currentBlock->insts, cursor, Register::t0,
                         Register::t1, alignment);
          storeWithOffset(currentBlock->insts, valueOffset + cursor,
                          Register::sp, Register::t0, alignment);
        }
      }
      break;
    }
    default:
      std::unreachable();
    }
  } else {
    auto &addrRegister = manager.registerMap.at(inst->ptrSSA.SSAName);
    if (inst->loadType->kind == llvmTypeKind::I32 ||
        inst->loadType->kind == llvmTypeKind::Ptr) {
      loadWithOffset(currentBlock->insts, 0, Register::t0, addrRegister);
      storeResult(currentBlock->insts, inst->resultSSA, Register::t0);
    } else if (inst->loadType->kind == llvmTypeKind::I8) {
      loadWithOffset(currentBlock->insts, 0, Register::t0, addrRegister, 1);
      storeResult(currentBlock->insts, inst->resultSSA, Register::t0);
    } else {
      auto size = getSizeOf(*inst->loadType);
      auto alignment = getAlignmentOf(*inst->loadType);
      const auto valueOffset = emitSSAOffset(inst->resultSSA);
      for (auto cursor = 0; cursor < size; cursor += alignment) {
        loadWithOffset(currentBlock->insts, cursor, Register::t0, addrRegister,
                       alignment);
        storeWithOffset(currentBlock->insts, valueOffset + cursor, Register::sp,
                        Register::t0, alignment);
      }
    }
  }
  return {};
}

std::any CodeGenerator::visitStoreInst(StoreInst *inst) {
  if (manager.stackOffsetMap.contains(inst->ptrSSA.SSAName)) {
    const auto &[tag, offset] = manager.stackOffsetMap.at(inst->ptrSSA.SSAName);
    switch (tag) {
    case stackTag::StackAddr: {
      if (inst->storeType->kind == llvmTypeKind::I32 ||
          inst->storeType->kind == llvmTypeKind::Ptr) {
        loadOperand(Register::t0, inst->storeValue);
        storeWithOffset(currentBlock->insts, offset, Register::sp,
                        Register::t0);
      } else if (inst->storeType->kind == llvmTypeKind::I8) {
        loadOperand(Register::t0, inst->storeValue);
        storeWithOffset(currentBlock->insts, offset, Register::sp, Register::t0,
                        1);
      } else {
        auto size = getSizeOf(*inst->storeType);
        if (size > 0) {
          auto alignment = getAlignmentOf(*inst->storeType);
          const auto &sourceSSA =
              std::get<Operand::SSA>(inst->storeValue.operand);
          const auto sourceOffset = emitSSAOffset(sourceSSA);
          for (auto cursor = 0; cursor < size; cursor += alignment) {
            loadWithOffset(currentBlock->insts, sourceOffset + cursor,
                           Register::t0, Register::sp, alignment);
            storeWithOffset(currentBlock->insts, offset + cursor, Register::sp,
                            Register::t0, alignment);
          }
        }
      }
      break;
    }
    case stackTag::StoredValue: {
      loadWithOffset(currentBlock->insts, offset, Register::t1, Register::sp);
      if (inst->storeType->kind == llvmTypeKind::I32 ||
          inst->storeType->kind == llvmTypeKind::Ptr) {
        loadOperand(Register::t0, inst->storeValue);
        storeWithOffset(currentBlock->insts, 0, Register::t1, Register::t0);
      } else if (inst->storeType->kind == llvmTypeKind::I8) {
        loadOperand(Register::t0, inst->storeValue);
        storeWithOffset(currentBlock->insts, 0, Register::t1, Register::t0, 1);
      } else {
        auto size = getSizeOf(*inst->storeType);
        if (size > 0) {
          auto alignment = getAlignmentOf(*inst->storeType);
          const auto &sourceSSA =
              std::get<Operand::SSA>(inst->storeValue.operand);
          const auto sourceOffset = emitSSAOffset(sourceSSA);
          for (auto cursor = 0; cursor < size; cursor += alignment) {
            loadWithOffset(currentBlock->insts, sourceOffset + cursor,
                           Register::t0, Register::sp, alignment);
            storeWithOffset(currentBlock->insts, cursor, Register::t1,
                            Register::t0, alignment);
          }
        }
      }
      break;
    }
    default:
      std::unreachable();
    }
  } else {
    auto &addrRegister = manager.registerMap.at(inst->ptrSSA.SSAName);
    if (inst->storeType->kind == llvmTypeKind::I32 ||
        inst->storeType->kind == llvmTypeKind::Ptr) {
      loadOperand(Register::t0, inst->storeValue);
      storeWithOffset(currentBlock->insts, 0, addrRegister, Register::t0);
    } else if (inst->storeType->kind == llvmTypeKind::I8) {
      loadOperand(Register::t0, inst->storeValue);
      storeWithOffset(currentBlock->insts, 0, addrRegister, Register::t0, 1);
    } else {
      auto size = getSizeOf(*inst->storeType);
      if (size > 0) {
        auto alignment = getAlignmentOf(*inst->storeType);
        const auto &sourceSSA =
            std::get<Operand::SSA>(inst->storeValue.operand);
        const auto sourceOffset = emitSSAOffset(sourceSSA);
        for (auto cursor = 0; cursor < size; cursor += alignment) {
          loadWithOffset(currentBlock->insts, sourceOffset + cursor,
                         Register::t0, Register::sp, alignment);
          storeWithOffset(currentBlock->insts, cursor, addrRegister,
                          Register::t0, alignment);
        }
      }
    }
  }
  return {};
}

std::any CodeGenerator::visitBinaryInst(BinaryInst *inst) {
  switch (inst->opKind) {
  case BinaryIntergerOperator::Add: {
    bool isLeftImm =
        std::holds_alternative<Operand::Immediate>(inst->leftChild.operand);
    bool isRightImm =
        std::holds_alternative<Operand::Immediate>(inst->rightChild.operand);
    if (isLeftImm && isRightImm) {
      auto leftValue = static_cast<uint32_t>(
          std::get<Operand::Immediate>(inst->leftChild.operand).getValue());
      auto rightValue = static_cast<uint32_t>(
          std::get<Operand::Immediate>(inst->rightChild.operand).getValue());
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_LiInst>(
          Register::t0, leftValue + rightValue));
    }
    if (isLeftImm && !isRightImm) {
      auto leftValue =
          std::get<Operand::Immediate>(inst->leftChild.operand).getValue();
      if (leftValue >= -2048 && leftValue <= 2047) {
        loadOperand(Register::t0, inst->rightChild);
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_AddiInst>(
            Register::t0, leftValue, Register::t0));
      } else {
        loadOperand(Register::t0, inst->leftChild);
        loadOperand(Register::t1, inst->rightChild);
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_AddInst>(
            Register::t0, Register::t1, Register::t0));
      }
    }
    if (!isLeftImm && isRightImm) {
      auto rightValue =
          std::get<Operand::Immediate>(inst->rightChild.operand).getValue();
      if (rightValue >= -2048 && rightValue <= 2047) {
        loadOperand(Register::t0, inst->leftChild);
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_AddiInst>(
            Register::t0, rightValue, Register::t0));
      } else {
        loadOperand(Register::t0, inst->leftChild);
        loadOperand(Register::t1, inst->rightChild);
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_AddInst>(
            Register::t0, Register::t1, Register::t0));
      }
    }
    if (!isLeftImm && !isRightImm) {
      loadOperand(Register::t0, inst->leftChild);
      loadOperand(Register::t1, inst->rightChild);
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_AddInst>(
          Register::t0, Register::t1, Register::t0));
    }
    break;
  }
  case BinaryIntergerOperator::Sub: {
    bool isLeftImm =
        std::holds_alternative<Operand::Immediate>(inst->leftChild.operand);
    bool isRightImm =
        std::holds_alternative<Operand::Immediate>(inst->rightChild.operand);
    if (isLeftImm && isRightImm) {
      auto leftValue = static_cast<uint32_t>(
          std::get<Operand::Immediate>(inst->leftChild.operand).getValue());
      auto rightValue = static_cast<uint32_t>(
          std::get<Operand::Immediate>(inst->rightChild.operand).getValue());
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_LiInst>(
          Register::t0, leftValue - rightValue));
    }
    if (isLeftImm && !isRightImm) {
      auto leftValue = static_cast<long long>(
          std::get<Operand::Immediate>(inst->leftChild.operand).getValue());
      if (-leftValue >= -2048 && -leftValue <= 2047) {
        loadOperand(Register::t0, inst->rightChild);
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_AddiInst>(
            Register::t0, -leftValue, Register::t0));
        currentBlock->insts.emplace_back(
            std::make_unique<RV32IM_NegInst>(Register::t0, Register::t0));
      } else {
        loadOperand(Register::t0, inst->leftChild);
        loadOperand(Register::t1, inst->rightChild);
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_SubInst>(
            Register::t0, Register::t1, Register::t0));
      }
    }
    if (!isLeftImm && isRightImm) {
      auto rightValue = static_cast<long long>(
          std::get<Operand::Immediate>(inst->rightChild.operand).getValue());
      if (-rightValue >= -2048 && -rightValue <= 2047) {
        loadOperand(Register::t0, inst->leftChild);
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_AddiInst>(
            Register::t0, -rightValue, Register::t0));
      } else {
        loadOperand(Register::t0, inst->leftChild);
        loadOperand(Register::t1, inst->rightChild);
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_SubInst>(
            Register::t0, Register::t1, Register::t0));
      }
    }
    if (!isLeftImm && !isRightImm) {
      loadOperand(Register::t0, inst->leftChild);
      loadOperand(Register::t1, inst->rightChild);
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_SubInst>(
          Register::t0, Register::t1, Register::t0));
    }
    break;
  }
  case BinaryIntergerOperator::Mul: {
    bool isLeftImm =
        std::holds_alternative<Operand::Immediate>(inst->leftChild.operand);
    bool isRightImm =
        std::holds_alternative<Operand::Immediate>(inst->rightChild.operand);
    if (isLeftImm && isRightImm) {
      auto leftValue = static_cast<uint64_t>(
          std::get<Operand::Immediate>(inst->leftChild.operand).getValue());
      auto rightValue = static_cast<uint64_t>(
          std::get<Operand::Immediate>(inst->rightChild.operand).getValue());
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_LiInst>(
          Register::t0, static_cast<uint32_t>(leftValue * rightValue)));
    } else {
      loadOperand(Register::t0, inst->leftChild);
      loadOperand(Register::t1, inst->rightChild);
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_MulInst>(
          Register::t0, Register::t1, Register::t0));
    }
    break;
  }
  case BinaryIntergerOperator::UDiv: {
    loadOperand(Register::t0, inst->leftChild);
    loadOperand(Register::t1, inst->rightChild);
    currentBlock->insts.emplace_back(std::make_unique<RV32IM_DivuInst>(
        Register::t0, Register::t1, Register::t0));
    break;
  }
  case BinaryIntergerOperator::SDiv: {
    loadOperand(Register::t0, inst->leftChild);
    const auto *immediate =
        std::get_if<Operand::Immediate>(&inst->rightChild.operand);
    const auto divisor = immediate ? immediate->getValue() : 0;
    if (divisor == 1) {
      break;
    }
    if (divisor > 0 &&
        std::has_single_bit(static_cast<std::uint32_t>(divisor))) {
      const auto shift = std::countr_zero(static_cast<std::uint32_t>(divisor));
      // Add divisor - 1 to negative dividends so the shift rounds toward zero.
      currentBlock->insts.emplace_back(
          std::make_unique<RV32IM_SraiInst>(Register::t0, 31, Register::t1));
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_SrliInst>(
          Register::t1, 32 - shift, Register::t1));
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_AddInst>(
          Register::t0, Register::t1, Register::t0));
      currentBlock->insts.emplace_back(
          std::make_unique<RV32IM_SraiInst>(Register::t0, shift, Register::t0));
    } else {
      loadOperand(Register::t1, inst->rightChild);
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_DivInst>(
          Register::t0, Register::t1, Register::t0));
    }
    break;
  }
  case BinaryIntergerOperator::URem: {
    loadOperand(Register::t0, inst->leftChild);
    loadOperand(Register::t1, inst->rightChild);
    currentBlock->insts.emplace_back(std::make_unique<RV32IM_RemuInst>(
        Register::t0, Register::t1, Register::t0));
    break;
  }
  case BinaryIntergerOperator::SRem: {
    const auto *immediate =
        std::get_if<Operand::Immediate>(&inst->rightChild.operand);
    const auto divisor = immediate ? immediate->getValue() : 0;
    if (divisor == 1) {
      loadOperand(Register::t0, 0);
      break;
    }
    loadOperand(Register::t0, inst->leftChild);
    if (divisor > 1 &&
        std::has_single_bit(static_cast<std::uint32_t>(divisor))) {
      const auto shift = std::countr_zero(static_cast<std::uint32_t>(divisor));
      const auto highBits = 32 - shift;
      const auto mask = divisor - 1;
      // Add divisor - 1 to negative dividends before masking off high bits.
      currentBlock->insts.emplace_back(
          std::make_unique<RV32IM_SraiInst>(Register::t0, 31, Register::t1));
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_SrliInst>(
          Register::t1, highBits, Register::t1));
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_AddInst>(
          Register::t0, Register::t1, Register::t0));
      if (mask <= 2047) {
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_AndiInst>(
            Register::t0, mask, Register::t0));
      } else {
        // Use shifts to clear the high bits if the mask is too large for andi.
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_SlliInst>(
            Register::t0, highBits, Register::t0));
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_SrliInst>(
            Register::t0, highBits, Register::t0));
      }
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_SubInst>(
          Register::t0, Register::t1, Register::t0));
    } else {
      loadOperand(Register::t1, inst->rightChild);
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_RemInst>(
          Register::t0, Register::t1, Register::t0));
    }
    break;
  }
  case BinaryIntergerOperator::Shl: {
    bool isLeftImm =
        std::holds_alternative<Operand::Immediate>(inst->leftChild.operand);
    bool isRightImm =
        std::holds_alternative<Operand::Immediate>(inst->rightChild.operand);
    if (isLeftImm && isRightImm) {
      auto leftValue =
          std::get<Operand::Immediate>(inst->leftChild.operand).getValue();
      auto rightValue =
          std::get<Operand::Immediate>(inst->rightChild.operand).getValue();
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_LiInst>(
          Register::t0, leftValue << rightValue));
    }
    if (isLeftImm && !isRightImm) {
      loadOperand(Register::t0, inst->leftChild);
      loadOperand(Register::t1, inst->rightChild);
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_SllInst>(
          Register::t0, Register::t1, Register::t0));
    }
    if (!isLeftImm && isRightImm) {
      auto rightValue = static_cast<uint32_t>(std::get<Operand::Immediate>(
                                                  inst->rightChild.operand)
                                                  .getValue()) &
                        31;
      loadOperand(Register::t0, inst->leftChild);
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_SlliInst>(
          Register::t0, rightValue, Register::t0));
    }
    if (!isLeftImm && !isRightImm) {
      loadOperand(Register::t0, inst->leftChild);
      loadOperand(Register::t1, inst->rightChild);
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_SllInst>(
          Register::t0, Register::t1, Register::t0));
    }
    break;
  }
  case BinaryIntergerOperator::LShr: {
    bool isLeftImm =
        std::holds_alternative<Operand::Immediate>(inst->leftChild.operand);
    bool isRightImm =
        std::holds_alternative<Operand::Immediate>(inst->rightChild.operand);
    if (isLeftImm && isRightImm) {
      auto leftValue = static_cast<uint32_t>(
          std::get<Operand::Immediate>(inst->leftChild.operand).getValue());
      auto rightValue = static_cast<uint32_t>(std::get<Operand::Immediate>(
                                                  inst->rightChild.operand)
                                                  .getValue()) &
                        31;
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_LiInst>(
          Register::t0, leftValue >> rightValue));
    }
    if (isLeftImm && !isRightImm) {
      loadOperand(Register::t0, inst->leftChild);
      loadOperand(Register::t1, inst->rightChild);
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_SrlInst>(
          Register::t0, Register::t1, Register::t0));
    }
    if (!isLeftImm && isRightImm) {
      auto rightValue = static_cast<uint32_t>(std::get<Operand::Immediate>(
                                                  inst->rightChild.operand)
                                                  .getValue()) &
                        31;
      loadOperand(Register::t0, inst->leftChild);
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_SrliInst>(
          Register::t0, rightValue, Register::t0));
    }
    if (!isLeftImm && !isRightImm) {
      loadOperand(Register::t0, inst->leftChild);
      loadOperand(Register::t1, inst->rightChild);
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_SrlInst>(
          Register::t0, Register::t1, Register::t0));
    }
    break;
  }
  case BinaryIntergerOperator::AShr: {
    bool isLeftImm =
        std::holds_alternative<Operand::Immediate>(inst->leftChild.operand);
    bool isRightImm =
        std::holds_alternative<Operand::Immediate>(inst->rightChild.operand);
    if (isLeftImm && isRightImm) {
      auto leftValue = static_cast<int32_t>(
          std::get<Operand::Immediate>(inst->leftChild.operand).getValue());
      auto rightValue = static_cast<uint32_t>(std::get<Operand::Immediate>(
                                                  inst->rightChild.operand)
                                                  .getValue()) &
                        31;
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_LiInst>(
          Register::t0, leftValue >> rightValue));
    }
    if (isLeftImm && !isRightImm) {
      loadOperand(Register::t0, inst->leftChild);
      loadOperand(Register::t1, inst->rightChild);
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_SraInst>(
          Register::t0, Register::t1, Register::t0));
    }
    if (!isLeftImm && isRightImm) {
      auto rightValue = static_cast<uint32_t>(std::get<Operand::Immediate>(
                                                  inst->rightChild.operand)
                                                  .getValue()) &
                        31;
      loadOperand(Register::t0, inst->leftChild);
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_SraiInst>(
          Register::t0, rightValue, Register::t0));
    }
    if (!isLeftImm && !isRightImm) {
      loadOperand(Register::t0, inst->leftChild);
      loadOperand(Register::t1, inst->rightChild);
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_SraInst>(
          Register::t0, Register::t1, Register::t0));
    }
    break;
  }
  case BinaryIntergerOperator::And: {
    bool isLeftImm =
        std::holds_alternative<Operand::Immediate>(inst->leftChild.operand);
    bool isRightImm =
        std::holds_alternative<Operand::Immediate>(inst->rightChild.operand);
    if (isLeftImm && isRightImm) {
      auto leftValue =
          std::get<Operand::Immediate>(inst->leftChild.operand).getValue();
      auto rightValue =
          std::get<Operand::Immediate>(inst->rightChild.operand).getValue();
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_LiInst>(
          Register::t0, leftValue & rightValue));
    }
    if (isLeftImm && !isRightImm) {
      auto leftValue =
          std::get<Operand::Immediate>(inst->leftChild.operand).getValue();
      if (leftValue >= -2048 && leftValue <= 2047) {
        loadOperand(Register::t0, inst->rightChild);
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_AndiInst>(
            Register::t0, leftValue, Register::t0));
      } else {
        loadOperand(Register::t0, inst->leftChild);
        loadOperand(Register::t1, inst->rightChild);
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_AndInst>(
            Register::t0, Register::t1, Register::t0));
      }
    }
    if (!isLeftImm && isRightImm) {
      auto rightValue =
          std::get<Operand::Immediate>(inst->rightChild.operand).getValue();
      if (rightValue >= -2048 && rightValue <= 2047) {
        loadOperand(Register::t0, inst->leftChild);
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_AndiInst>(
            Register::t0, rightValue, Register::t0));
      } else {
        loadOperand(Register::t0, inst->leftChild);
        loadOperand(Register::t1, inst->rightChild);
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_AndInst>(
            Register::t0, Register::t1, Register::t0));
      }
    }
    if (!isLeftImm && !isRightImm) {
      loadOperand(Register::t0, inst->leftChild);
      loadOperand(Register::t1, inst->rightChild);
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_AndInst>(
          Register::t0, Register::t1, Register::t0));
    }
    break;
  }
  case BinaryIntergerOperator::Or: {
    bool isLeftImm =
        std::holds_alternative<Operand::Immediate>(inst->leftChild.operand);
    bool isRightImm =
        std::holds_alternative<Operand::Immediate>(inst->rightChild.operand);
    if (isLeftImm && isRightImm) {
      auto leftValue =
          std::get<Operand::Immediate>(inst->leftChild.operand).getValue();
      auto rightValue =
          std::get<Operand::Immediate>(inst->rightChild.operand).getValue();
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_LiInst>(
          Register::t0, leftValue | rightValue));
    }
    if (isLeftImm && !isRightImm) {
      auto leftValue =
          std::get<Operand::Immediate>(inst->leftChild.operand).getValue();
      if (leftValue >= -2048 && leftValue <= 2047) {
        loadOperand(Register::t0, inst->rightChild);
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_OriInst>(
            Register::t0, leftValue, Register::t0));
      } else {
        loadOperand(Register::t0, inst->leftChild);
        loadOperand(Register::t1, inst->rightChild);
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_OrInst>(
            Register::t0, Register::t1, Register::t0));
      }
    }
    if (!isLeftImm && isRightImm) {
      auto rightValue =
          std::get<Operand::Immediate>(inst->rightChild.operand).getValue();
      if (rightValue >= -2048 && rightValue <= 2047) {
        loadOperand(Register::t0, inst->leftChild);
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_OriInst>(
            Register::t0, rightValue, Register::t0));
      } else {
        loadOperand(Register::t0, inst->leftChild);
        loadOperand(Register::t1, inst->rightChild);
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_OrInst>(
            Register::t0, Register::t1, Register::t0));
      }
    }
    if (!isLeftImm && !isRightImm) {
      loadOperand(Register::t0, inst->leftChild);
      loadOperand(Register::t1, inst->rightChild);
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_OrInst>(
          Register::t0, Register::t1, Register::t0));
    }
    break;
  }
  case BinaryIntergerOperator::Xor: {
    bool isLeftImm =
        std::holds_alternative<Operand::Immediate>(inst->leftChild.operand);
    bool isRightImm =
        std::holds_alternative<Operand::Immediate>(inst->rightChild.operand);
    if (isLeftImm && isRightImm) {
      auto leftValue =
          std::get<Operand::Immediate>(inst->leftChild.operand).getValue();
      auto rightValue =
          std::get<Operand::Immediate>(inst->rightChild.operand).getValue();
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_LiInst>(
          Register::t0, leftValue ^ rightValue));
    }
    if (isLeftImm && !isRightImm) {
      auto leftValue =
          std::get<Operand::Immediate>(inst->leftChild.operand).getValue();
      if (leftValue >= -2048 && leftValue <= 2047) {
        loadOperand(Register::t0, inst->rightChild);
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_XoriInst>(
            Register::t0, leftValue, Register::t0));
      } else {
        loadOperand(Register::t0, inst->leftChild);
        loadOperand(Register::t1, inst->rightChild);
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_XorInst>(
            Register::t0, Register::t1, Register::t0));
      }
    }
    if (!isLeftImm && isRightImm) {
      auto rightValue =
          std::get<Operand::Immediate>(inst->rightChild.operand).getValue();
      if (rightValue >= -2048 && rightValue <= 2047) {
        loadOperand(Register::t0, inst->leftChild);
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_XoriInst>(
            Register::t0, rightValue, Register::t0));
      } else {
        loadOperand(Register::t0, inst->leftChild);
        loadOperand(Register::t1, inst->rightChild);
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_XorInst>(
            Register::t0, Register::t1, Register::t0));
      }
    }
    if (!isLeftImm && !isRightImm) {
      loadOperand(Register::t0, inst->leftChild);
      loadOperand(Register::t1, inst->rightChild);
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_XorInst>(
          Register::t0, Register::t1, Register::t0));
    }
    break;
  }
    std::unreachable();
  }
  storeResult(currentBlock->insts, inst->resultPtr, Register::t0);
  return {};
}

std::any CodeGenerator::visitICmpInst(ICmpInst *inst) {
  auto generateLessThan = [&](const Operand &a, const Operand &b,
                              bool isUnsigned) {
    auto generateCmpInst = [&] {
      if (isUnsigned) {
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_SltuInst>(
            Register::t0, Register::t1, Register::t0));
      } else {
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_SltInst>(
            Register::t0, Register::t1, Register::t0));
      }
    };
    bool isLeftImm = std::holds_alternative<Operand::Immediate>(a.operand);
    bool isRightImm = std::holds_alternative<Operand::Immediate>(b.operand);
    if (isLeftImm && isRightImm) {
      if (isUnsigned) {
        auto leftValue = static_cast<uint32_t>(
            std::get<Operand::Immediate>(a.operand).getValue());
        auto rightValue = static_cast<uint32_t>(
            std::get<Operand::Immediate>(b.operand).getValue());
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_LiInst>(
            Register::t0, leftValue < rightValue));
      } else {
        auto leftValue = static_cast<int32_t>(
            std::get<Operand::Immediate>(a.operand).getValue());
        auto rightValue = static_cast<int32_t>(
            std::get<Operand::Immediate>(b.operand).getValue());
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_LiInst>(
            Register::t0, leftValue < rightValue));
      }
    }
    if (isLeftImm && !isRightImm) {
      loadOperand(Register::t0, a);
      loadOperand(Register::t1, b);
      generateCmpInst();
    }
    if (!isLeftImm && isRightImm) {
      auto rightValue = static_cast<int32_t>(
          std::get<Operand::Immediate>(b.operand).getValue());
      if (rightValue >= -2048 && rightValue <= 2047) {
        loadOperand(Register::t0, a);
        if (isUnsigned) {
          currentBlock->insts.emplace_back(std::make_unique<RV32IM_SltiuInst>(
              Register::t0, rightValue, Register::t0));
        } else {
          currentBlock->insts.emplace_back(std::make_unique<RV32IM_SltiInst>(
              Register::t0, rightValue, Register::t0));
        }
      } else {
        loadOperand(Register::t0, a);
        loadOperand(Register::t1, b);
        generateCmpInst();
      }
    }
    if (!isLeftImm && !isRightImm) {
      loadOperand(Register::t0, a);
      loadOperand(Register::t1, b);
      generateCmpInst();
    }
  };
  auto generateEqual = [&](const Operand &a, const Operand &b) {
    bool isLeftImm = std::holds_alternative<Operand::Immediate>(a.operand);
    bool isRightImm = std::holds_alternative<Operand::Immediate>(b.operand);
    if (isLeftImm && isRightImm) {
      auto leftValue = std::get<Operand::Immediate>(a.operand).getValue();
      auto rightValue = std::get<Operand::Immediate>(b.operand).getValue();
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_LiInst>(
          Register::t0, leftValue == rightValue));
    } else {
      loadOperand(Register::t0, a);
      loadOperand(Register::t1, b);
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_XorInst>(
          Register::t0, Register::t1, Register::t0));
      currentBlock->insts.emplace_back(
          std::make_unique<RV32IM_SltiuInst>(Register::t0, 1, Register::t0));
    }
  };
  switch (inst->opKind) {
  case ICmpOperator::Eq: {
    generateEqual(inst->leftChild, inst->rightChild);
    break;
  }
  case ICmpOperator::Ne: {
    generateEqual(inst->leftChild, inst->rightChild);
    currentBlock->insts.emplace_back(
        std::make_unique<RV32IM_XoriInst>(Register::t0, 1, Register::t0));
    break;
  }
  case ICmpOperator::Ugt: {
    generateLessThan(inst->rightChild, inst->leftChild, true);
    break;
  }
  case ICmpOperator::Uge: {
    generateLessThan(inst->leftChild, inst->rightChild, true);
    currentBlock->insts.emplace_back(
        std::make_unique<RV32IM_XoriInst>(Register::t0, 1, Register::t0));
    break;
  }
  case ICmpOperator::Ult: {
    generateLessThan(inst->leftChild, inst->rightChild, true);
    break;
  }
  case ICmpOperator::Ule: {
    generateLessThan(inst->rightChild, inst->leftChild, true);
    currentBlock->insts.emplace_back(
        std::make_unique<RV32IM_XoriInst>(Register::t0, 1, Register::t0));
    break;
  }
  case ICmpOperator::Sgt: {
    generateLessThan(inst->rightChild, inst->leftChild, false);
    break;
  }
  case ICmpOperator::Sge: {
    generateLessThan(inst->leftChild, inst->rightChild, false);
    currentBlock->insts.emplace_back(
        std::make_unique<RV32IM_XoriInst>(Register::t0, 1, Register::t0));
    break;
  }
  case ICmpOperator::Slt: {
    generateLessThan(inst->leftChild, inst->rightChild, false);
    break;
  }
  case ICmpOperator::Sle: {
    generateLessThan(inst->rightChild, inst->leftChild, false);
    currentBlock->insts.emplace_back(
        std::make_unique<RV32IM_XoriInst>(Register::t0, 1, Register::t0));
    break;
  }
    std::unreachable();
  }
  storeResult(currentBlock->insts, inst->resultPtr, Register::t0);
  return {};
}

std::any CodeGenerator::visitCastInst(CastInst *inst) {
  loadOperand(Register::t0, inst->castObj);
  storeResult(currentBlock->insts, inst->resultPtr, Register::t0);
  return {};
}

std::any CodeGenerator::visitCallInst(CallInst *inst) {
  auto transferParameter = [&](const TypeModule &type, Register rd,
                               const Operand &op) {
    switch (type.kind) {
    case llvmTypeKind::I32:
    case llvmTypeKind::I8:
    case llvmTypeKind::I1:
    case llvmTypeKind::Ptr: {
      loadOperand(rd, op);
      break;
    }
    case llvmTypeKind::Array:
    case llvmTypeKind::Struct: {
      if (getSizeOf(type) == 0) {
        break;
      }
      const auto &parameterSSA = std::get<Operand::SSA>(op.operand);
      loadOperand(rd, emitSSAOffset(parameterSSA));
      currentBlock->insts.emplace_back(
          std::make_unique<RV32IM_AddInst>(Register::sp, rd, rd));
      break;
    }
    default:
      std::unreachable();
    }
  };

  const auto &saveSet = manager.getSaveSet(inst);
  auto offset = manager.callSaveOffset;
  saveSet.forEach([&](Register reg) {
    storeWithOffset(currentBlock->insts, offset,
                    Register::sp, reg);
    offset += 4;
  });

  for (auto i = 0; i < inst->params.size(); ++i) {
    const auto &[type, operand] = inst->params[i];
    switch (i) {
    case 0: {
      transferParameter(*type, Register::a0, operand);
      break;
    }
    case 1: {
      transferParameter(*type, Register::a1, operand);
      break;
    }
    case 2: {
      transferParameter(*type, Register::a2, operand);
      break;
    }
    case 3: {
      transferParameter(*type, Register::a3, operand);
      break;
    }
    case 4: {
      transferParameter(*type, Register::a4, operand);
      break;
    }
    case 5: {
      transferParameter(*type, Register::a5, operand);
      break;
    }
    case 6: {
      transferParameter(*type, Register::a6, operand);
      break;
    }
    case 7: {
      transferParameter(*type, Register::a7, operand);
      break;
    }
    default: {
      switch (type->kind) {
      case llvmTypeKind::I32:
      case llvmTypeKind::I8:
      case llvmTypeKind::I1:
      case llvmTypeKind::Ptr: {
        loadOperand(Register::t1, operand);
        storeWithOffset(currentBlock->insts, (i - 8) << 2, Register::sp,
                        Register::t1);
        break;
      }
      case llvmTypeKind::Array:
      case llvmTypeKind::Struct: {
        if (getSizeOf(*type) == 0) {
          break;
        }
        const auto &parameterSSA = std::get<Operand::SSA>(operand.operand);
        loadOperand(Register::t1, emitSSAOffset(parameterSSA));
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_AddInst>(
            Register::t1, Register::sp, Register::t1));
        storeWithOffset(currentBlock->insts, (i - 8) << 2, Register::sp,
                        Register::t1);
        break;
      }
      default:
        std::unreachable();
      }
      break;
    }
    }
  }
  currentBlock->insts.emplace_back(
      std::make_unique<RV32IM_CallInst>(getAssemblyName(inst->calleeName)));
  if (inst->resultPtr) {
    receiveParameter(currentBlock->insts, *inst->resultType, Register::a0,
                     *inst->resultPtr);
  }

  offset = manager.callSaveOffset;
  saveSet.forEach([&](Register reg) {
    loadWithOffset(currentBlock->insts, offset,
                    reg, Register::sp);
    offset += 4;
  });
  return {};
}

std::any CodeGenerator::visitGEPInst(GEPInst *inst) {
  if (inst->indexOfElements.size() == 1) {
    loadOperand(Register::t0, inst->indexOfElements.front());
    loadOperand(Register::t1, getSizeOf(*inst->getObjType));
    currentBlock->insts.emplace_back(std::make_unique<RV32IM_MulInst>(
        Register::t0, Register::t1, Register::t0));
    loadOperand(Register::t1, inst->initialPtr);
    currentBlock->insts.emplace_back(std::make_unique<RV32IM_AddInst>(
        Register::t0, Register::t1, Register::t0));
  } else {
    if (inst->getObjType->kind == llvmTypeKind::Array) {
      loadOperand(Register::t0, inst->indexOfElements[1]);
      loadOperand(Register::t1, getSizeOf(*inst->getObjType->innerType));
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_MulInst>(
          Register::t0, Register::t1, Register::t0));
      loadOperand(Register::t1, inst->initialPtr);
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_AddInst>(
          Register::t0, Register::t1, Register::t0));
    } else {
      auto layout = modules->layout(*inst->getObjType);
      auto index =
          std::get<Operand::Immediate>(inst->indexOfElements[1].operand)
              .getValue();
      loadOperand(Register::t0, inst->initialPtr);
      auto indexValue =
          manager.distributeLayout(*inst->getObjType).fieldOffset->at(index);
      if (indexValue <= 2047) {
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_AddiInst>(
            Register::t0, indexValue, Register::t0));
      } else {
        loadOperand(Register::t1, indexValue);
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_AddInst>(
            Register::t0, Register::t1, Register::t0));
      }
    }
  }
  storeResult(currentBlock->insts, inst->resultPtr, Register::t0);
  return {};
}

std::any CodeGenerator::visitInsertvalueInst(InsertvalueInst *inst) {
  auto resultStartOffset = emitSSAOffset(inst->resultPtr);
  if (inst->aggregatePtr.SSAName != "poison") {
    auto size = getSizeOf(*inst->aggregateType);
    auto alignment = getAlignmentOf(*inst->aggregateType);
    auto sourceOffset = emitSSAOffset(inst->aggregatePtr);
    for (auto cursor = 0; cursor < size; cursor += alignment) {
      loadWithOffset(currentBlock->insts, sourceOffset + cursor, Register::t0,
                     Register::sp, alignment);
      storeWithOffset(currentBlock->insts, resultStartOffset + cursor,
                      Register::sp, Register::t0, alignment);
    }
  }
  auto insertValue = [&](const TypeModule &innerType, std::size_t insertOffset,
                         const Operand &value) {
    if (innerType.kind == llvmTypeKind::I32 ||
        innerType.kind == llvmTypeKind::Ptr) {
      loadOperand(Register::t0, value);
      storeWithOffset(currentBlock->insts, insertOffset, Register::sp,
                      Register::t0);
    } else if (innerType.kind == llvmTypeKind::I8) {
      loadOperand(Register::t0, value);
      storeWithOffset(currentBlock->insts, insertOffset, Register::sp,
                      Register::t0, 1);
    } else {
      if (auto sizeOfElement = getSizeOf(innerType); sizeOfElement > 0) {
        auto alignment = getAlignmentOf(innerType);
        const auto &sourceSSA = std::get<Operand::SSA>(value.operand);
        const auto sourceOffset = emitSSAOffset(sourceSSA);
        for (auto cursor = 0; cursor < sizeOfElement; cursor += alignment) {
          loadWithOffset(currentBlock->insts, sourceOffset + cursor,
                         Register::t0, Register::sp, alignment);
          storeWithOffset(currentBlock->insts, insertOffset + cursor,
                          Register::sp, Register::t0, alignment);
        }
      }
    }
  };
  if (inst->indexOfElements.size() == 1) {
    auto index = inst->indexOfElements.front();
    if (inst->aggregateType->kind == llvmTypeKind::Array) {
      auto &innerType = *inst->aggregateType->innerType;
      auto sizeOfElement = getSizeOf(innerType);
      auto insertOffset = resultStartOffset + sizeOfElement * index;
      insertValue(innerType, insertOffset, inst->newElementValue);
    } else if (inst->aggregateType->kind == llvmTypeKind::Struct) {
      auto &innerType = *inst->newElementType;
      auto insertOffset =
          resultStartOffset +
          (*getLayoutOf(*inst->aggregateType).fieldOffset)[index];
      insertValue(innerType, insertOffset, inst->newElementValue);
    }
  } else {
    std::unreachable();
  }
  return {};
}

std::any CodeGenerator::visitExtractvalueInst(ExtractvalueInst *inst) {
  auto extractValue = [&](const TypeModule &extractType,
                          std::size_t extractFromOffset,
                          const auto &resultSSA) {
    if (extractType.kind == llvmTypeKind::I32 ||
        extractType.kind == llvmTypeKind::Ptr) {
      loadWithOffset(currentBlock->insts, extractFromOffset, Register::t0,
                     Register::sp);
      storeResult(currentBlock->insts, resultSSA, Register::t0);
    } else if (extractType.kind == llvmTypeKind::I8) {
      loadWithOffset(currentBlock->insts, extractFromOffset, Register::t0,
                     Register::sp, 1);
      storeResult(currentBlock->insts, resultSSA, Register::t0);
    } else {
      if (auto sizeOfElement = getSizeOf(extractType); sizeOfElement > 0) {
        auto alignment = getAlignmentOf(extractType);
        auto extractToOffset = emitSSAOffset(resultSSA);
        for (auto cursor = 0; cursor < sizeOfElement; cursor += alignment) {
          loadWithOffset(currentBlock->insts, extractFromOffset + cursor,
                         Register::t0, Register::sp, alignment);
          storeWithOffset(currentBlock->insts, extractToOffset + cursor,
                          Register::sp, Register::t0, alignment);
        }
      }
    }
  };
  auto sourceOffset = emitSSAOffset(inst->aggregateValue);
  if (inst->indexOfElements.size() == 1) {
    auto index = inst->indexOfElements.front();
    if (inst->aggregateType->kind == llvmTypeKind::Array) {
      auto &innerType = *inst->aggregateType->innerType;
      auto sizeOfElement = getSizeOf(innerType);
      auto extractFromOffset = sourceOffset + sizeOfElement * index;
      extractValue(*inst->extractType, extractFromOffset, inst->resultPtr);
    } else if (inst->aggregateType->kind == llvmTypeKind::Struct) {
      auto extractFromOffset =
          sourceOffset +
          (*getLayoutOf(*inst->aggregateType).fieldOffset)[index];
      extractValue(*inst->extractType, extractFromOffset, inst->resultPtr);
    }
  } else {
    std::unreachable();
  }
  return {};
}

std::any CodeGenerator::visitBrInst(BrInst *inst) {
  emitPhiAssemble(phiSourceBlock, inst->jumpTarget);
  return {};
}

std::any CodeGenerator::visitCondInst(CondInst *inst) {
  phiTransferStation.emplace(std::pair{phiSourceBlock, inst->trueTarget}, 0);
  phiTransferStation.emplace(std::pair{phiSourceBlock, inst->falseTarget}, 0);
  std::string truePhiTransferName = generatePhiTransferStation(
      manager.currentFunction, phiSourceBlock, inst->trueTarget);
  std::string falsePhiTransferName = generatePhiTransferStation(
      manager.currentFunction, phiSourceBlock, inst->falseTarget);
  if (auto icmpIterator = manager.branchComparisonTable.find(phiSourceBlock);
      icmpIterator != manager.branchComparisonTable.end()) {
    auto *cmp = icmpIterator->second;
    loadOperand(Register::t0, cmp->leftChild);
    loadOperand(Register::t1, cmp->rightChild);
    switch (cmp->opKind) {
    case ICmpOperator::Eq: {
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_BeqInst>(
          Register::t0, Register::t1, truePhiTransferName));
      break;
    }
    case ICmpOperator::Ne: {
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_BneInst>(
          Register::t0, Register::t1, truePhiTransferName));
      break;
    }
    case ICmpOperator::Sgt: {
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_BltInst>(
          Register::t1, Register::t0, truePhiTransferName));
      break;
    }
    case ICmpOperator::Sge: {
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_BgeInst>(
          Register::t0, Register::t1, truePhiTransferName));
      break;
    }
    case ICmpOperator::Slt: {
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_BltInst>(
          Register::t0, Register::t1, truePhiTransferName));
      break;
    }
    case ICmpOperator::Sle: {
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_BgeInst>(
          Register::t1, Register::t0, truePhiTransferName));
      break;
    }
    default:
      break;
    }
    currentBlock->insts.emplace_back(
        std::make_unique<RV32IM_JInst>(falsePhiTransferName));
  } else {
    loadOperand(Register::t0, inst->cond);
    currentBlock->insts.emplace_back(
        std::make_unique<RV32IM_BnezInst>(Register::t0, truePhiTransferName));
    currentBlock->insts.emplace_back(
        std::make_unique<RV32IM_BeqzInst>(Register::t0, falsePhiTransferName));
  }
  auto *currentBlockCopy = currentBlock;
  auto &currentFunction = assemble->functions.back();
  currentFunction->blocks.emplace_back(
      std::make_unique<RV32IM_BasicBlock>(truePhiTransferName));
  currentBlock = currentFunction->blocks.back().get();
  emitPhiAssemble(phiSourceBlock, inst->trueTarget);
  currentFunction->blocks.emplace_back(
      std::make_unique<RV32IM_BasicBlock>(falsePhiTransferName));
  currentBlock = currentFunction->blocks.back().get();
  emitPhiAssemble(phiSourceBlock, inst->falseTarget);
  currentBlock = currentBlockCopy;
  return {};
}

std::any CodeGenerator::visitReturnInst(ReturnInst *inst) {
  // Return a scalar value or the address of a nonempty aggregate in a0.
  if (inst->returnValue) {
    switch (inst->returnType->kind) {
    case llvmTypeKind::I32:
    case llvmTypeKind::I8:
    case llvmTypeKind::I1:
    case llvmTypeKind::Ptr: {
      loadOperand(Register::a0, *inst->returnValue);
      break;
    }
    case llvmTypeKind::Array:
    case llvmTypeKind::Struct: {
      if (getSizeOf(*inst->returnType)) {
        const auto &returnSSA =
            std::get<Operand::SSA>(inst->returnValue->operand);
        loadOperand(Register::a0, emitSSAOffset(returnSSA));
        currentBlock->insts.emplace_back(std::make_unique<RV32IM_AddInst>(
            Register::a0, Register::sp, Register::a0));
      }
      break;
    }
    default:
      std::unreachable();
    }
  }
  // Restore the saved return address, if any, and release the stack frame.
  if (auto size = manager.frameSize) {
    auto &currentFunction = manager.currentFunction;
    if (currentFunction->hasCall) {
      loadWithOffset(currentBlock->insts, static_cast<int>(size) - 4,
                     Register::ra, Register::sp);
    }
    auto offset = static_cast<int>(size);
    if (offset >= -2048 && offset <= 2047) {
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_AddiInst>(
          Register::sp, offset, Register::sp));
    } else {
      currentBlock->insts.emplace_back(
          std::make_unique<RV32IM_LiInst>(Register::t2, offset));
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_AddInst>(
          Register::sp, Register::t2, Register::sp));
    }
  }
  currentBlock->insts.emplace_back(std::make_unique<RV32IM_RetInst>());
  return {};
}

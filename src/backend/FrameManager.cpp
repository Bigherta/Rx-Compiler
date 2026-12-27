#include "FrameManager.hpp"
#include "IRGenerator.hpp"
#include <algorithm>
#include <cstddef>
#include <variant>

FrameManager::FrameManager(const RegisterManager &registerManager)
    : modules(registerManager.modules), registerManager(registerManager) {}

void FrameManager::clear() {
  stackOffsetMap.clear();
  registerMap.clear();
  branchComparisonTable.clear();
  currentOffset = frameSize = 0;
}

const RegisterSet &FrameManager::getSaveSet(CallInst *call) const {
  return registerManager.allocateResult.at(currentFunction).saveSet.at(call);
}

std::any FrameManager::visitPhiInst(PhiInst *inst) {
  if (registerMap.contains(inst->resultSSA.SSAName)) {
    return {};
  }
  auto resultLayout = distributeLayout(*inst->type);
  alignUp(resultLayout.alignment);
  stackOffsetMap.emplace(inst->resultSSA.SSAName,
                         std::make_pair(StackTag::StoredValue, currentOffset));
  currentOffset += resultLayout.size;
  return {};
}

std::any FrameManager::visitAllocaInst(AllocaInst *inst) {
  auto objectLayout = modules->layout(*inst->allocaType);
  alignUp(objectLayout.alignment);
  stackOffsetMap.emplace(inst->ptrSSA.SSAName,
                         std::make_pair(StackTag::StackAddr, currentOffset));
  currentOffset += objectLayout.size;
  return {};
}

std::any FrameManager::visitLoadInst(LoadInst *inst) {
  if (registerMap.contains(inst->resultSSA.SSAName)) {
    return {};
  }
  auto resultLayout = distributeLayout(*inst->loadType);
  alignUp(resultLayout.alignment);
  stackOffsetMap.emplace(inst->resultSSA.SSAName,
                         std::make_pair(StackTag::StoredValue, currentOffset));
  currentOffset += resultLayout.size;
  return {};
}

std::any FrameManager::visitBinaryInst(BinaryInst *inst) {
  if (registerMap.contains(inst->resultPtr.SSAName)) {
    return {};
  }
  auto resultLayout = distributeLayout(*inst->type);
  alignUp(resultLayout.alignment);
  stackOffsetMap.emplace(inst->resultPtr.SSAName,
                         std::make_pair(StackTag::StoredValue, currentOffset));
  currentOffset += resultLayout.size;
  return {};
}

std::any FrameManager::visitICmpInst(ICmpInst *inst) {
  if (registerMap.contains(inst->resultPtr.SSAName)) {
    return {};
  }
  auto resultLayout = distributeLayout(TypeModule(LLVMTypeKind::I1));
  alignUp(resultLayout.alignment);
  stackOffsetMap.emplace(inst->resultPtr.SSAName,
                         std::make_pair(StackTag::StoredValue, currentOffset));
  currentOffset += resultLayout.size;
  return {};
}

std::any FrameManager::visitCastInst(CastInst *inst) {
  if (registerMap.contains(inst->resultPtr.SSAName)) {
    return {};
  }
  auto resultLayout = distributeLayout(*inst->toType);
  alignUp(resultLayout.alignment);
  stackOffsetMap.emplace(inst->resultPtr.SSAName,
                         std::make_pair(StackTag::StoredValue, currentOffset));
  currentOffset += resultLayout.size;
  return {};
}

std::any FrameManager::visitCallInst(CallInst *inst) {
  if (currentFunction) {
    currentFunction->hasCall = true;
  }
  if (inst->resultPtr && !registerMap.contains(inst->resultPtr->SSAName)) {
    auto resultLayout = distributeLayout(*inst->resultType);
    alignUp(resultLayout.alignment);
    stackOffsetMap.emplace(
        inst->resultPtr->SSAName,
        std::make_pair(StackTag::StoredValue, currentOffset));
    currentOffset += resultLayout.size;
  }
  return {};
}

std::any FrameManager::visitGEPInst(GEPInst *inst) {
  if (registerMap.contains(inst->resultPtr.SSAName)) {
    return {};
  }
  auto resultLayout = distributeLayout(TypeModule(LLVMTypeKind::Ptr));
  alignUp(resultLayout.alignment);
  stackOffsetMap.emplace(inst->resultPtr.SSAName,
                         std::make_pair(StackTag::StoredValue, currentOffset));
  currentOffset += resultLayout.size;
  return {};
}

std::any FrameManager::visitInsertValueInst(InsertValueInst *inst) {
  auto resultLayout = distributeLayout(*inst->aggregateType);
  alignUp(resultLayout.alignment);
  stackOffsetMap.emplace(inst->resultPtr.SSAName,
                         std::make_pair(StackTag::StoredValue, currentOffset));
  currentOffset += resultLayout.size;
  return {};
}

std::any FrameManager::visitExtractValueInst(ExtractValueInst *inst) {
  if (registerMap.contains(inst->resultPtr.SSAName)) {
    return {};
  }
  auto resultLayout = distributeLayout(*inst->extractType);
  alignUp(resultLayout.alignment);
  stackOffsetMap.emplace(inst->resultPtr.SSAName,
                         std::make_pair(StackTag::StoredValue, currentOffset));
  currentOffset += resultLayout.size;
  return {};
}

TypeLayout FrameManager::distributeLayout(const TypeModule &type) const {
  switch (type.kind) {
  case LLVMTypeKind::I32:
  case LLVMTypeKind::I8:
  case LLVMTypeKind::Ptr:
  case LLVMTypeKind::I1:
    return {4, 4};
  case LLVMTypeKind::Array:
  case LLVMTypeKind::Struct:
    return modules->layout(type);
  default:
    std::unreachable();
  }
}

void FrameManager::alignUp(std::size_t alignment) {
  currentOffset = (currentOffset + alignment - 1) / alignment * alignment;
}

std::any FrameManager::visitFunctionModule(FunctionModule *function) {
  currentFunction = function;
  const auto &info = registerManager.allocateResult.at(function);
  std::size_t maxCallSize = 0;
  for (auto *callee : registerManager.getCallees(function)) {
    maxCallSize = std::max(
        maxCallSize, registerManager.allocateResult.at(callee).stackArgSize);
  }
  currentOffset = callSaveOffset = maxCallSize;
  std::size_t maxSaveCount = 0;
  registerMap = info.registerMap;
  for (const auto &[call, regs] : info.saveSet) {
    maxSaveCount = std::max(maxSaveCount, regs.count());
  }
  alignUp(4);
  currentOffset += maxSaveCount * 4;
  for (const auto &[type, paramSSA] : function->paramTypes) {
    if (registerMap.contains(paramSSA.SSAName)) {
      continue;
    }
    auto resultLayout = distributeLayout(*type);
    alignUp(resultLayout.alignment);
    stackOffsetMap.emplace(
        paramSSA.SSAName, std::make_pair(StackTag::StoredValue, currentOffset));
    currentOffset += resultLayout.size;
  }
  std::size_t maxPhiSize = 0;
  for (const auto &[blockName, basicBlock] : function->basicBlocks) {
    std::size_t currentPhiSize = 0;
    for (const auto &phi : basicBlock->phis) {
      auto layout = distributeLayout(*phi->type);
      currentPhiSize = (currentPhiSize + layout.alignment - 1) /
                       layout.alignment * layout.alignment;
      currentPhiSize += layout.size;
    }
    maxPhiSize = std::max(maxPhiSize, currentPhiSize);
    basicBlock->accept(this);
  }
  alignUp(4);
  phiStartOffset = currentOffset;
  currentOffset += maxPhiSize;
  // Reserve a stack slot for the return address (ra).
  if (function->hasCall) {
    alignUp(4);
    currentOffset += 4;
  }
  frameSize = ((currentOffset + 15) >> 4) << 4;
  return {};
}

std::any FrameManager::visitBasicBlock(BasicBlock *node) {
  ICmpInst *lastIcmp = nullptr;
  if (auto *cond = dynamic_cast<CondBrInst *>(node->terminator.get());
      cond && !node->insts.empty()) {
    auto *icmp = dynamic_cast<ICmpInst *>(node->insts.back().get());
    if (icmp && icmp->hasSingleUse && cond->cond == Operand(icmp->resultPtr)) {
      auto isZero = [](const Operand &operand) {
        auto *imm = std::get_if<Operand::Immediate>(&operand.operand);
        return imm && imm->getValue() == 0;
      };
      const bool isByteZeroTest =
          icmp->cmpType->kind == LLVMTypeKind::I8 &&
          (icmp->opKind == ICmpOperator::Eq ||
           icmp->opKind == ICmpOperator::Ne) &&
          (isZero(icmp->leftChild) || isZero(icmp->rightChild));
      if (icmp->cmpType->kind == LLVMTypeKind::I32 || isByteZeroTest) {
        lastIcmp = icmp;
        branchComparisonTable.emplace(node, icmp);
      }
    }
  }
  for (const auto &phi : node->phis) {
    phi->accept(this);
  }
  for (const auto &inst : node->insts) {
    if (lastIcmp && inst.get() == lastIcmp) {
      continue;
    }
    inst->accept(this);
  }
  return {};
}

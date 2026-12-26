#include "CodeGenerator.hpp"
#include "AsmProgram.hpp"
#include "IRGenerator.hpp"
#include <bit>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <utility>
#include <variant>

CodeGenerator::CodeGenerator(AsmProgram &assemble,
                             const RegisterManager &registerManager)
    : modules(registerManager.modules), assemble(&assemble),
      manager(registerManager), registerManager(registerManager) {}

std::string CodeGenerator::getAssemblyName(const std::string &name) {
  // The dotted name cannot collide with an Rx identifier.
  return name == "main" ? ".rx.source_main" : name;
}

std::string CodeGenerator::generateBlockName(const FunctionModule *function,
                                             const BasicBlock *block) const {
  return "." + function->functionName + "_" + block->blockName;
}

std::string CodeGenerator::generatePhiTransferStation(
    const FunctionModule *function, BasicBlock *source, BasicBlock *merge) {
  auto iterator = phiTransferStation.find(std::pair{source, merge});
  if (iterator != phiTransferStation.end()) {
    return "." + function->functionName + "_" + source->blockName + "_" +
           merge->blockName + "_" + std::to_string(iterator->second++);
  }
  std::unreachable();
}

void CodeGenerator::emitStackAddress(Register rd, std::size_t offset) {
  if (offset <= 2047) {
    currentBlock->insts.emplace_back(std::make_unique<RV32IM_AddiInst>(
        Register::sp, static_cast<int>(offset), rd));
  } else {
    currentBlock->insts.emplace_back(std::make_unique<RV32IM_LiInst>(
        Register::t2, static_cast<int>(offset)));
    currentBlock->insts.emplace_back(
        std::make_unique<RV32IM_AddInst>(Register::sp, Register::t2, rd));
  }
}

void CodeGenerator::loadOperand(Register rd, const Operand &operand) {
  if (std::holds_alternative<Operand::SSA>(operand.operand)) {
    const auto &name = std::get<Operand::SSA>(operand.operand).SSAName;
    if (manager.stackOffsetMap.contains(name)) {
      const auto &[tag, offset] = manager.stackOffsetMap.at(name);
      if (tag == StackTag::StackAddr) {
        emitStackAddress(rd, offset);
      } else {
        loadWithOffset(currentBlock->insts, offset, rd, Register::sp);
      }
    } else {
      auto rs = manager.registerMap.at(name);
      if (rd != rs) {
        currentBlock->insts.emplace_back(
            std::make_unique<RV32IM_MvInst>(rd, rs));
      }
    }
  } else if (std::holds_alternative<Operand::Immediate>(operand.operand)) {
    auto imm = std::get<Operand::Immediate>(operand.operand);
    currentBlock->insts.emplace_back(
        std::make_unique<RV32IM_LiInst>(rd, imm.getValue()));
  } else if (std::holds_alternative<Operand::Null>(operand.operand)) {
    currentBlock->insts.emplace_back(std::make_unique<RV32IM_LiInst>(rd, 0));
  } else {
    std::unreachable();
  }
}

std::size_t CodeGenerator::emitSSAOffset(const Operand::SSA &operand) const {
  return manager.stackOffsetMap.at(operand.SSAName).second;
}

Location CodeGenerator::emitSSALocation(const Operand::SSA &operand) const {
  if (manager.stackOffsetMap.contains(operand.SSAName)) {
    return emitSSAOffset(operand);
  } else {
    return manager.registerMap.at(operand.SSAName);
  }
}

void CodeGenerator::conservativePhiCopy(BasicBlock *source, BasicBlock *merge) {
  auto loadPhiOperandWithOffset = [&](const auto &phi,
                                      const Operand::SSA &operand,
                                      std::size_t targetOffset) {
    switch (phi->type->kind) {
    case LLVMTypeKind::I32:
    case LLVMTypeKind::I8:
    case LLVMTypeKind::I1:
    case LLVMTypeKind::Ptr: {
      loadOperand(Register::t0, operand);
      storeWithOffset(currentBlock->insts, targetOffset, Register::sp,
                      Register::t0);
      break;
    }
    case LLVMTypeKind::Array:
    case LLVMTypeKind::Struct: {
      const auto layout = manager.distributeLayout(*phi->type);
      auto size = layout.size;
      auto alignment = layout.alignment;
      auto sourceOffset = emitSSAOffset(operand);
      for (auto cursor = 0; cursor < size; cursor += alignment) {
        loadWithOffset(currentBlock->insts, sourceOffset + cursor, Register::t0,
                       Register::sp, alignment);
        storeWithOffset(currentBlock->insts, targetOffset + cursor,
                        Register::sp, Register::t0, alignment);
      }
      break;
    }
    default:
      std::unreachable();
    }
  };
  std::size_t offset = *manager.phiStartOffset;
  for (const auto &phi : merge->phis) {
    if (auto layout = manager.distributeLayout(*phi->type); layout.size) {
      offset =
          (offset + layout.alignment - 1) / layout.alignment * layout.alignment;
      for (const auto &[operand, block] : phi->incoming) {
        if (source == block) {
          if (std::holds_alternative<Operand::SSA>(operand.operand)) {
            const auto &sourceSSA = std::get<Operand::SSA>(operand.operand);
            if (merge->phis.size() == 1) {
              loadPhiOperandWithOffset(phi, sourceSSA,
                                       emitSSAOffset(phi->resultSSA));
              return;
            }
            loadPhiOperandWithOffset(phi, sourceSSA, offset);
          }
        }
      }

      offset += layout.size;
    }
  }
  offset = *manager.phiStartOffset;
  for (const auto &phi : merge->phis) {
    if (auto layout = manager.distributeLayout(*phi->type); layout.size) {
      offset =
          (offset + layout.alignment - 1) / layout.alignment * layout.alignment;
      for (const auto &[operand, block] : phi->incoming) {
        if (source == block) {
          if (phi->type->kind == LLVMTypeKind::Array ||
              phi->type->kind == LLVMTypeKind::Struct) {
            auto resultOffset = emitSSAOffset(phi->resultSSA);
            for (std::size_t cursor = 0; cursor < layout.size;
                 cursor += layout.alignment) {
              loadWithOffset(currentBlock->insts, offset + cursor, Register::t0,
                             Register::sp, layout.alignment);
              storeWithOffset(currentBlock->insts, resultOffset + cursor,
                              Register::sp, Register::t0, layout.alignment);
            }
          } else if (std::holds_alternative<Operand::SSA>(operand.operand)) {
            loadWithOffset(currentBlock->insts, offset, Register::t0,
                           Register::sp);
            storeResult(currentBlock->insts, phi->resultSSA, Register::t0);
          } else {
            emitScalarPhiCopy(operand, phi->resultSSA);
          }
        }
      }
      offset += layout.size;
    }
  }
}

void CodeGenerator::emitScalarPhiCopy(const Operand &src,
                                      const Operand::SSA &dst) {
  if (auto it = manager.registerMap.find(dst.SSAName);
      it != manager.registerMap.end()) {
    loadOperand(it->second, src);
  } else {
    loadOperand(Register::t0, src);
    storeResult(currentBlock->insts, dst, Register::t0);
  }
}

void CodeGenerator::emitCopy(std::vector<std::unique_ptr<RV32IM_Inst>> &insts,
                             const Location &source, const Location &target) {
  if (source.getRegister() && target.getRegister()) {
    auto *sourceReg = source.getRegister();
    auto *targetReg = target.getRegister();
    insts.emplace_back(std::make_unique<RV32IM_MvInst>(*targetReg, *sourceReg));
  }
  if (source.getOffset() && target.getRegister()) {
    auto *sourceOffset = source.getOffset();
    auto *targetReg = target.getRegister();
    loadWithOffset(insts, *sourceOffset, *targetReg, Register::sp);
  }
  if (source.getRegister() && target.getOffset()) {
    auto *sourceReg = source.getRegister();
    auto *targetOffset = target.getOffset();
    storeWithOffset(insts, *targetOffset, Register::sp, *sourceReg);
  }
  if (source.getOffset() && target.getOffset()) {
    auto *sourceOffset = source.getOffset();
    auto *targetOffset = target.getOffset();
    loadWithOffset(insts, *sourceOffset, Register::t0, Register::sp);
    storeWithOffset(insts, *targetOffset, Register::sp, Register::t0);
  }
}

void CodeGenerator::parallelCopy(
    std::unordered_map<Location, Location> &copies) {
  std::unordered_map<Location, Location> currentStore;
  for (const auto &[target, source] : copies) {
    currentStore.emplace(source, source);
  }
  std::deque<Location> readyQueue;
  for (const auto &[target, source] : copies) {
    if (!currentStore.contains(target)) {
      readyQueue.emplace_back(target);
    }
  }
  while (!copies.empty()) {
    while (!readyQueue.empty()) {
      // Copy the value from its current location to a ready destination.
      auto targetLocation = readyQueue.front();
      readyQueue.pop_front();
      auto originalSourceLocation = copies.at(targetLocation);
      auto currentSourceLocation = currentStore.at(originalSourceLocation);
      emitCopy(currentBlock->insts, currentSourceLocation, targetLocation);
      // Record where later copies can find the original value.
      currentStore.at(originalSourceLocation) = targetLocation;
      // Remove the completed copy from the pending set.
      copies.erase(targetLocation);
      // Queue the old source if it is now safe to overwrite.
      if (originalSourceLocation == currentSourceLocation &&
          copies.contains(originalSourceLocation)) {
        readyQueue.emplace_back(originalSourceLocation);
      }
    }
    if (copies.empty()) {
      break;
    }
    // Save one value in t1 to break the cycle of pending copies.
    auto target = copies.begin()->first;
    Location tempReg{Register::t1};
    emitCopy(currentBlock->insts, target, tempReg);
    currentStore.at(target) = tempReg;
    readyQueue.emplace_back(target);
  }
}

void CodeGenerator::emitPhiAssemble(BasicBlock *source, BasicBlock *merge) {
  if (!merge->phis.empty()) {
    bool existAggregatePhi = false;
    for (const auto &phi : merge->phis) {
      existAggregatePhi |= phi->type->kind == LLVMTypeKind::Array ||
                           phi->type->kind == LLVMTypeKind::Struct;
    }
    if (existAggregatePhi) {
      conservativePhiCopy(source, merge);
    } else {
      std::unordered_map<Location, Location> original;
      std::vector<std::pair<const Operand *, const Operand::SSA *>>
          deferredCopies;
      for (const auto &phi : merge->phis) {
        for (const auto &[operand, block] : phi->incoming) {
          if (block != source) {
            continue;
          }
          // Defer stack addresses so they can be computed from sp.
          if (auto *ssa = std::get_if<Operand::SSA>(&operand.operand);
              ssa && (manager.registerMap.contains(ssa->SSAName) ||
                      manager.stackOffsetMap.at(ssa->SSAName).first ==
                          StackTag::StoredValue)) {
            auto sourceLocation = emitSSALocation(*ssa);
            auto targetLocation = emitSSALocation(phi->resultSSA);
            if (sourceLocation != targetLocation) {
              original.emplace(targetLocation, sourceLocation);
            }
          } else {
            deferredCopies.emplace_back(std::pair{&operand, &phi->resultSSA});
          }
        }
      }
      parallelCopy(original);
      for (const auto &[sourceOperand, targetSSA] : deferredCopies) {
        emitScalarPhiCopy(*sourceOperand, *targetSSA);
      }
    }
  }
  currentBlock->insts.emplace_back(std::make_unique<RV32IM_JInst>(
      generateBlockName(manager.currentFunction, merge)));
}

std::size_t CodeGenerator::getSizeOf(const TypeModule &type) const {
  return modules->layout(type).size;
}

std::size_t CodeGenerator::getAlignmentOf(const TypeModule &type) const {
  return modules->layout(type).alignment;
}

TypeLayout CodeGenerator::getLayoutOf(const TypeModule &type) const {
  return modules->layout(type);
}

void CodeGenerator::loadWithOffset(
    std::vector<std::unique_ptr<RV32IM_Inst>> &insts, int offset, Register rd,
    Register rs1, std::size_t alignment) {
  if (alignment == 4) {
    if (offset >= -2048 && offset <= 2047) {
      if (rs1 == Register::sp && !insts.empty()) {
        if (auto *store = dynamic_cast<RV32IM_SwInst *>(insts.back().get());
            store && store->rs1 == rs1 && store->imm == offset) {
          if (store->rs2 != rd) {
            insts.emplace_back(std::make_unique<RV32IM_MvInst>(rd, store->rs2));
          }
          return;
        }
      }
      insts.emplace_back(std::make_unique<RV32IM_LwInst>(rs1, offset, rd));
    } else {
      insts.emplace_back(std::make_unique<RV32IM_LiInst>(Register::t2, offset));
      insts.emplace_back(
          std::make_unique<RV32IM_AddInst>(rs1, Register::t2, Register::t2));
      insts.emplace_back(std::make_unique<RV32IM_LwInst>(Register::t2, 0, rd));
    }
  } else {
    if (offset >= -2048 && offset <= 2047) {
      insts.emplace_back(std::make_unique<RV32IM_LbuInst>(rs1, offset, rd));
    } else {
      insts.emplace_back(std::make_unique<RV32IM_LiInst>(Register::t2, offset));
      insts.emplace_back(
          std::make_unique<RV32IM_AddInst>(rs1, Register::t2, Register::t2));
      insts.emplace_back(std::make_unique<RV32IM_LbuInst>(Register::t2, 0, rd));
    }
  }
}

void CodeGenerator::storeWithOffset(
    std::vector<std::unique_ptr<RV32IM_Inst>> &insts, int offset, Register rs1,
    Register rs2, std::size_t alignment) {
  if (alignment == 4) {
    if (offset >= -2048 && offset <= 2047) {
      insts.emplace_back(std::make_unique<RV32IM_SwInst>(rs1, rs2, offset));
    } else {
      insts.emplace_back(std::make_unique<RV32IM_LiInst>(Register::t2, offset));
      insts.emplace_back(
          std::make_unique<RV32IM_AddInst>(rs1, Register::t2, Register::t2));
      insts.emplace_back(std::make_unique<RV32IM_SwInst>(Register::t2, rs2, 0));
    }
  } else {
    if (offset >= -2048 && offset <= 2047) {
      insts.emplace_back(std::make_unique<RV32IM_SbInst>(rs1, rs2, offset));
    } else {
      insts.emplace_back(std::make_unique<RV32IM_LiInst>(Register::t2, offset));
      insts.emplace_back(
          std::make_unique<RV32IM_AddInst>(rs1, Register::t2, Register::t2));
      insts.emplace_back(std::make_unique<RV32IM_SbInst>(Register::t2, rs2, 0));
    }
  }
}

void CodeGenerator::storeResult(
    std::vector<std::unique_ptr<RV32IM_Inst>> &insts,
    const Operand::SSA &result, Register rs) {
  if (manager.stackOffsetMap.contains(result.SSAName)) {
    storeWithOffset(insts, emitSSAOffset(result), Register::sp, rs);
  } else {
    auto rd = manager.registerMap.at(result.SSAName);
    if (rd != rs) {
      insts.emplace_back(std::make_unique<RV32IM_MvInst>(rd, rs));
    }
  }
}

void CodeGenerator::copyAggregate(
    std::vector<std::unique_ptr<RV32IM_Inst>> &insts, const TypeModule &type,
    Register srcBase, std::size_t srcOffset, Register dstBase,
    std::size_t dstOffset) {
  const auto layout = getLayoutOf(type);
  for (std::size_t i = 0; i < layout.size; i += layout.alignment) {
    loadWithOffset(insts, srcOffset + i, Register::t0, srcBase,
                   layout.alignment);
    storeWithOffset(insts, dstOffset + i, dstBase, Register::t0,
                    layout.alignment);
  }
}

void CodeGenerator::receiveParameter(
    std::vector<std::unique_ptr<RV32IM_Inst>> &insts, const TypeModule &type,
    Register rs, const Operand::SSA &parameterSSA) {
  switch (type.kind) {
  case LLVMTypeKind::I32:
  case LLVMTypeKind::I8:
  case LLVMTypeKind::I1:
  case LLVMTypeKind::Ptr: {
    storeResult(insts, parameterSSA, rs);
    break;
  }
  case LLVMTypeKind::Array:
  case LLVMTypeKind::Struct: {
    copyAggregate(insts, type, rs, 0, Register::sp,
                  emitSSAOffset(parameterSSA));
    break;
  }
  default:
    std::unreachable();
  }
}

void CodeGenerator::generateWrapperMainFunction() {
  auto saveRegs = registerManager.getMainSaveRegs();
  assemble->functions.emplace_back(std::make_unique<RV32IM_Function>("main"));
  auto &currentFunction = assemble->functions.back();
  auto size = saveRegs.count() << 2;
  auto frameSize = ((size + 15) >> 4 << 4);
  currentFunction->insts.emplace_back(std::make_unique<RV32IM_AddiInst>(
      Register::sp, -static_cast<int>(frameSize), Register::sp));
  auto offset = 0;
  saveRegs.forEach([&](Register reg) {
    storeWithOffset(currentFunction->insts, offset, Register::sp, reg);
    offset += 4;
  });
  currentFunction->insts.emplace_back(
      std::make_unique<RV32IM_CallInst>(getAssemblyName("main")));
  offset = 0;
  saveRegs.forEach([&](Register reg) {
    loadWithOffset(currentFunction->insts, offset, reg, Register::sp);
    offset += 4;
  });
  currentFunction->insts.emplace_back(
      std::make_unique<RV32IM_LiInst>(Register::a0, 0));
  currentFunction->insts.emplace_back(
      std::make_unique<RV32IM_AddiInst>(Register::sp, frameSize, Register::sp));
  currentFunction->insts.emplace_back(std::make_unique<RV32IM_RetInst>());
}

std::any CodeGenerator::visitFunctionModule(FunctionModule *module) {
  if (module->state != FunctionState::Defined) {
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
  std::size_t emptyParamNum = 0;
  auto &info = registerManager.allocateResult.at(module);
  for (auto i = 0; i < module->paramTypes.size(); ++i) {
    const auto &type = *module->paramTypes[i].first;
    const auto &param = module->paramTypes[i].second;
    if (auto layout = manager.distributeLayout(type); layout.size) {
      if (auto *offset = info.parameters[i - emptyParamNum].getOffset()) {
        loadWithOffset(currentFunction->insts, manager.frameSize + *offset,
                       Register::t1, Register::sp);
        receiveParameter(currentFunction->insts, type, Register::t1, param);
      }
    } else {
      emptyParamNum++;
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
    case StackTag::StackAddr: {
      if (inst->loadType->kind == LLVMTypeKind::I32 ||
          inst->loadType->kind == LLVMTypeKind::Ptr) {
        loadWithOffset(currentBlock->insts, ptrOffset, Register::t0,
                       Register::sp);
        storeResult(currentBlock->insts, inst->resultSSA, Register::t0);
      } else if (inst->loadType->kind == LLVMTypeKind::I8) {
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
    case StackTag::StoredValue: {
      loadWithOffset(currentBlock->insts, ptrOffset, Register::t1,
                     Register::sp);
      if (inst->loadType->kind == LLVMTypeKind::I32 ||
          inst->loadType->kind == LLVMTypeKind::Ptr) {
        loadWithOffset(currentBlock->insts, 0, Register::t0, Register::t1);
        storeResult(currentBlock->insts, inst->resultSSA, Register::t0);
      } else if (inst->loadType->kind == LLVMTypeKind::I8) {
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
    if (inst->loadType->kind == LLVMTypeKind::I32 ||
        inst->loadType->kind == LLVMTypeKind::Ptr) {
      loadWithOffset(currentBlock->insts, 0, Register::t0, addrRegister);
      storeResult(currentBlock->insts, inst->resultSSA, Register::t0);
    } else if (inst->loadType->kind == LLVMTypeKind::I8) {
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
    case StackTag::StackAddr: {
      if (inst->storeType->kind == LLVMTypeKind::I32 ||
          inst->storeType->kind == LLVMTypeKind::Ptr) {
        loadOperand(Register::t0, inst->storeValue);
        storeWithOffset(currentBlock->insts, offset, Register::sp,
                        Register::t0);
      } else if (inst->storeType->kind == LLVMTypeKind::I8) {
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
    case StackTag::StoredValue: {
      loadWithOffset(currentBlock->insts, offset, Register::t1, Register::sp);
      if (inst->storeType->kind == LLVMTypeKind::I32 ||
          inst->storeType->kind == LLVMTypeKind::Ptr) {
        loadOperand(Register::t0, inst->storeValue);
        storeWithOffset(currentBlock->insts, 0, Register::t1, Register::t0);
      } else if (inst->storeType->kind == LLVMTypeKind::I8) {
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
    if (inst->storeType->kind == LLVMTypeKind::I32 ||
        inst->storeType->kind == LLVMTypeKind::Ptr) {
      loadOperand(Register::t0, inst->storeValue);
      storeWithOffset(currentBlock->insts, 0, addrRegister, Register::t0);
    } else if (inst->storeType->kind == LLVMTypeKind::I8) {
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
  case BinaryIntegerOperator::Add: {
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
  case BinaryIntegerOperator::Sub: {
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
  case BinaryIntegerOperator::Mul: {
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
  case BinaryIntegerOperator::UDiv: {
    loadOperand(Register::t0, inst->leftChild);
    loadOperand(Register::t1, inst->rightChild);
    currentBlock->insts.emplace_back(std::make_unique<RV32IM_DivuInst>(
        Register::t0, Register::t1, Register::t0));
    break;
  }
  case BinaryIntegerOperator::SDiv: {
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
  case BinaryIntegerOperator::URem: {
    loadOperand(Register::t0, inst->leftChild);
    loadOperand(Register::t1, inst->rightChild);
    currentBlock->insts.emplace_back(std::make_unique<RV32IM_RemuInst>(
        Register::t0, Register::t1, Register::t0));
    break;
  }
  case BinaryIntegerOperator::SRem: {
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
  case BinaryIntegerOperator::Shl: {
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
  case BinaryIntegerOperator::LShr: {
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
  case BinaryIntegerOperator::AShr: {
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
  case BinaryIntegerOperator::And: {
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
  case BinaryIntegerOperator::Or: {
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
  case BinaryIntegerOperator::Xor: {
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
  const auto &saveSet = manager.getSaveSet(inst);
  auto offset = manager.callSaveOffset;
  saveSet.forEach([&](Register reg) {
    storeWithOffset(currentBlock->insts, offset, Register::sp, reg);
    offset += 4;
  });
  const auto &calleeInfo = registerManager.allocateResult.at(
      registerManager.getFunctionByName(inst->calleeName));
  if (calleeInfo.hasSRet) {
    // Non-void calls retain their result SSA even when the value is discarded.
    emitStackAddress(Register::t0, emitSSAOffset(inst->resultPtr.value()));
    storeWithOffset(currentBlock->insts, 0, Register::sp, Register::t0);
  }
  std::size_t emptyParamNum = 0;
  std::unordered_map<Location, Location> paramCopies;
  std::vector<std::pair<const Operand *, std::size_t>> deferredCopies;
  for (auto i = 0; i < inst->params.size(); ++i) {
    const auto &[type, operand] = inst->params[i];
    if (auto layout = manager.distributeLayout(*type); layout.size) {
      switch (type->kind) {
      case LLVMTypeKind::I32:
      case LLVMTypeKind::I8:
      case LLVMTypeKind::I1:
      case LLVMTypeKind::Ptr: {
        if (auto *ssa = std::get_if<Operand::SSA>(&operand.operand)) {
          if (manager.stackOffsetMap.contains(ssa->SSAName) &&
              manager.stackOffsetMap.at(ssa->SSAName).first ==
                  StackTag::StackAddr) {
            deferredCopies.emplace_back(&operand, i - emptyParamNum);
          } else if (calleeInfo.parameters[i - emptyParamNum] !=
                     emitSSALocation(*ssa)) {
            paramCopies.emplace(calleeInfo.parameters[i - emptyParamNum],
                                emitSSALocation(*ssa));
          }
        } else {
          deferredCopies.emplace_back(&operand, i - emptyParamNum);
        }
        break;
      }
      case LLVMTypeKind::Array:
      case LLVMTypeKind::Struct: {
        const auto &ssa = std::get<Operand::SSA>(operand.operand);
        emitStackAddress(Register::t0, emitSSAOffset(ssa));
        storeWithOffset(currentBlock->insts,
                        *calleeInfo.parameters[i - emptyParamNum].getOffset(),
                        Register::sp, Register::t0);
        break;
      }
      default:
        std::unreachable();
      }
    } else {
      emptyParamNum++;
    }
  }
  parallelCopy(paramCopies);
  for (const auto &[sourceOperand, index] : deferredCopies) {
    const auto &target = calleeInfo.parameters[index];
    if (auto *reg = target.getRegister()) {
      loadOperand(*reg, *sourceOperand);
    } else {
      loadOperand(Register::t0, *sourceOperand);
      storeWithOffset(currentBlock->insts, *target.getOffset(), Register::sp,
                      Register::t0);
    }
  }
  currentBlock->insts.emplace_back(
      std::make_unique<RV32IM_CallInst>(getAssemblyName(inst->calleeName)));
  if (inst->resultPtr && calleeInfo.returnReg) {
    storeResult(currentBlock->insts, *inst->resultPtr, *calleeInfo.returnReg);
  }

  offset = manager.callSaveOffset;
  saveSet.forEach([&](Register reg) {
    loadWithOffset(currentBlock->insts, offset, reg, Register::sp);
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
    if (inst->getObjType->kind == LLVMTypeKind::Array) {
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

std::any CodeGenerator::visitInsertValueInst(InsertValueInst *inst) {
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
    if (innerType.kind == LLVMTypeKind::I32 ||
        innerType.kind == LLVMTypeKind::Ptr) {
      loadOperand(Register::t0, value);
      storeWithOffset(currentBlock->insts, insertOffset, Register::sp,
                      Register::t0);
    } else if (innerType.kind == LLVMTypeKind::I8) {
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
    if (inst->aggregateType->kind == LLVMTypeKind::Array) {
      auto &innerType = *inst->aggregateType->innerType;
      auto sizeOfElement = getSizeOf(innerType);
      auto insertOffset = resultStartOffset + sizeOfElement * index;
      insertValue(innerType, insertOffset, inst->newElementValue);
    } else if (inst->aggregateType->kind == LLVMTypeKind::Struct) {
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

std::any CodeGenerator::visitExtractValueInst(ExtractValueInst *inst) {
  auto extractValue = [&](const TypeModule &extractType,
                          std::size_t extractFromOffset,
                          const auto &resultSSA) {
    if (extractType.kind == LLVMTypeKind::I32 ||
        extractType.kind == LLVMTypeKind::Ptr) {
      loadWithOffset(currentBlock->insts, extractFromOffset, Register::t0,
                     Register::sp);
      storeResult(currentBlock->insts, resultSSA, Register::t0);
    } else if (extractType.kind == LLVMTypeKind::I8) {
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
    if (inst->aggregateType->kind == LLVMTypeKind::Array) {
      auto &innerType = *inst->aggregateType->innerType;
      auto sizeOfElement = getSizeOf(innerType);
      auto extractFromOffset = sourceOffset + sizeOfElement * index;
      extractValue(*inst->extractType, extractFromOffset, inst->resultPtr);
    } else if (inst->aggregateType->kind == LLVMTypeKind::Struct) {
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

std::any CodeGenerator::visitCondBrInst(CondBrInst *inst) {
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
    case ICmpOperator::Ugt: {
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_BltuInst>(
          Register::t1, Register::t0, truePhiTransferName));
      break;
    }
    case ICmpOperator::Uge: {
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_BgeuInst>(
          Register::t0, Register::t1, truePhiTransferName));
      break;
    }
    case ICmpOperator::Ult: {
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_BltuInst>(
          Register::t0, Register::t1, truePhiTransferName));
      break;
    }
    case ICmpOperator::Ule: {
      currentBlock->insts.emplace_back(std::make_unique<RV32IM_BgeuInst>(
          Register::t1, Register::t0, truePhiTransferName));
      break;
    }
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
  const auto &info = registerManager.allocateResult.at(manager.currentFunction);
  if (info.hasSRet) {
    // The caller's 0(sp) is frameSize(sp) until we release this frame.
    const auto &src = std::get<Operand::SSA>(inst->returnValue.value().operand);
    loadWithOffset(currentBlock->insts, manager.frameSize, Register::t1,
                   Register::sp);
    copyAggregate(currentBlock->insts, *inst->returnType, Register::sp,
                  emitSSAOffset(src), Register::t1, 0);
  } else if (info.returnReg && inst->returnValue) {
    loadOperand(*info.returnReg, *inst->returnValue);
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

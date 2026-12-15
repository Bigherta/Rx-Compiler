#pragma once

#include "Assemble.hpp"
#include "FrameManager.hpp"
#include "IRBaseVisitor.hpp"
#include "IRGenerator.hpp"
#include "RegisterManager.hpp"
#include <any>
#include <cstddef>
#include <memory>
#include <string>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

class CodeGenerator : public IRBaseVisitor {
private:
  IRModules *modules;
  Assemble *assemble;
  RV32IM_BasicBlock *currentBlock = nullptr;
  BasicBlock *phiSourceBlock = nullptr;
  FrameManager manager;
  const RegisterManager &registerManager;
  std::map<std::pair<BasicBlock *, BasicBlock *>, std::size_t>
      phiTransferStation;

public:
  CodeGenerator(Assemble &assemble, const RegisterManager &registerManager)
      : modules(registerManager.modules), assemble(&assemble),
        manager(registerManager), registerManager(registerManager) {}
  std::any visitFunctionModule(FunctionModule *node) override;
  std::any visitBasicBlock(BasicBlock *node) override;
  std::any visitLoadInst(LoadInst *node) override;
  std::any visitStoreInst(StoreInst *node) override;
  std::any visitBinaryInst(BinaryInst *node) override;
  std::any visitICmpInst(ICmpInst *node) override;
  std::any visitCastInst(CastInst *node) override;
  std::any visitCallInst(CallInst *node) override;
  std::any visitGEPInst(GEPInst *node) override;
  std::any visitInsertvalueInst(InsertvalueInst *node) override;
  std::any visitExtractvalueInst(ExtractvalueInst *node) override;
  std::any visitBrInst(BrInst *node) override;
  std::any visitCondInst(CondInst *node) override;
  std::any visitReturnInst(ReturnInst *node) override;

private:
  static std::string getAssemblyName(const std::string &name) {
    // Reserve global main for the ABI wrapper. Rx identifiers cannot contain dots.
    return name == "main" ? ".rx.source_main" : name;
  }

  std::string generateBlockName(const FunctionModule *function,
                                const BasicBlock *block) const {
    return "." + function->functionName + "_" + block->blockName;
  }
  std::string generatePhiTransferStation(const FunctionModule *function,
                                         BasicBlock *source,
                                         BasicBlock *merge) {
    auto iterator = phiTransferStation.find(std::pair{source, merge});
    if (iterator != phiTransferStation.end()) {
      return "." + function->functionName + "_" + source->blockName + "_" +
             merge->blockName + "_" + std::to_string(iterator->second++);
    }
    std::unreachable();
  }
  void loadOperand(Register rd, const Operand &operand) {
    if (std::holds_alternative<Operand::SSA>(operand.operand)) {
      const auto &name = std::get<Operand::SSA>(operand.operand).SSAName;
      if (manager.stackOffsetMap.contains(name)) {
        const auto &[tag, offset] = manager.stackOffsetMap.at(name);
        if (tag == stackTag::StackAddr) {
          if (offset <= 2047) {
            currentBlock->insts.emplace_back(std::make_unique<RV32IM_AddiInst>(
                Register::sp, static_cast<int>(offset), rd));
          } else {
            currentBlock->insts.emplace_back(std::make_unique<RV32IM_LiInst>(
                Register::t2, static_cast<int>(offset)));
            currentBlock->insts.emplace_back(std::make_unique<RV32IM_AddInst>(
                Register::sp, Register::t2, rd));
          }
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
  std::size_t emitOperandOffset(const Operand::SSA &operand) const {
    return manager.stackOffsetMap.at(operand.SSAName).second;
  }
  bool canCopyPhisDirectly(const BasicBlock *source,
                           const BasicBlock *merge) const {
    auto locationOf = [&](const Operand::SSA &ssa)
        -> std::optional<std::variant<Register, std::size_t>> {
      if (auto it = manager.registerMap.find(ssa.SSAName);
          it != manager.registerMap.end()) {
        return it->second;
      }
      const auto &[tag, offset] = manager.stackOffsetMap.at(ssa.SSAName);
      if (tag == stackTag::StackAddr) {
        return std::nullopt;
      }
      return offset;
    };
    std::unordered_set<std::variant<Register, std::size_t>> written;
    for (const auto &phi : merge->phis) {
      const auto kind = phi->type->kind;
      if (kind == llvmTypeKind::Array || kind == llvmTypeKind::Struct) {
        return false;
      }
      const auto dst = locationOf(phi->resultSSA).value();
      for (const auto &[operand, block] : phi->incoming) {
        if (block != source) {
          continue;
        }
        if (const auto *ssa = std::get_if<Operand::SSA>(&operand.operand)) {
          const auto src = locationOf(*ssa);
          if (src == dst) {
            continue;
          }
          if (src && written.contains(*src)) {
            return false;
          }
        }
        written.insert(dst);
      }
    }
    return true;
  }
  void emitPhiAssemble(BasicBlock *source, BasicBlock *merge) {
    if (!merge->phis.empty()) {
      auto emitScalarPhiCopy = [&](const Operand &src,
                                   const Operand::SSA &dst) {
        if (auto it = manager.registerMap.find(dst.SSAName);
            it != manager.registerMap.end()) {
          loadOperand(it->second, src);
        } else {
          loadOperand(Register::t0, src);
          storeResult(currentBlock->insts, dst, Register::t0);
        }
      };
      auto loadPhiOperand = [&](const auto &phi, const auto &sourceOperand,
                                const auto &targetOperand) {
        switch (phi->type->kind) {
        case llvmTypeKind::I32:
        case llvmTypeKind::I8:
        case llvmTypeKind::I1:
        case llvmTypeKind::Ptr: {
          emitScalarPhiCopy(sourceOperand, targetOperand);
          break;
        }
        case llvmTypeKind::Array:
        case llvmTypeKind::Struct: {
          const auto layout = manager.distributeLayout(*phi->type);
          auto size = layout.size;
          auto alignment = layout.alignment;
          auto sourceOffset = emitOperandOffset(sourceOperand);
          auto targetOffset = emitOperandOffset(targetOperand);
          for (auto cursor = 0; cursor < size; cursor += alignment) {
            loadWithOffset(currentBlock->insts, sourceOffset + cursor,
                           Register::t0, Register::sp, alignment);
            storeWithOffset(currentBlock->insts, targetOffset + cursor,
                            Register::sp, Register::t0, alignment);
          }
          break;
        }
        default:
          std::unreachable();
        }
      };
      auto loadPhiOperandWithOffset = [&](const auto &phi,
                                          const Operand::SSA &operand,
                                          std::size_t targetOffset) {
        switch (phi->type->kind) {
        case llvmTypeKind::I32:
        case llvmTypeKind::I8:
        case llvmTypeKind::I1:
        case llvmTypeKind::Ptr: {
          loadOperand(Register::t0, operand);
          storeWithOffset(currentBlock->insts, targetOffset, Register::sp,
                          Register::t0);
          break;
        }
        case llvmTypeKind::Array:
        case llvmTypeKind::Struct: {
          const auto layout = manager.distributeLayout(*phi->type);
          auto size = layout.size;
          auto alignment = layout.alignment;
          auto sourceOffset = emitOperandOffset(operand);
          for (auto cursor = 0; cursor < size; cursor += alignment) {
            loadWithOffset(currentBlock->insts, sourceOffset + cursor,
                           Register::t0, Register::sp, alignment);
            storeWithOffset(currentBlock->insts, targetOffset + cursor,
                            Register::sp, Register::t0, alignment);
          }
          break;
        }
        default:
          std::unreachable();
        }
      };
      if (merge->phis.size() == 1 || canCopyPhisDirectly(source, merge)) {
        for (const auto &phi : merge->phis) {
          if (!manager.distributeLayout(*phi->type).size) {
            continue;
          }
          for (const auto &[operand, block] : phi->incoming) {
            if (source == block) {
              if (std::holds_alternative<Operand::SSA>(operand.operand)) {
                const auto &sourceSSA = std::get<Operand::SSA>(operand.operand);
                loadPhiOperand(phi, sourceSSA, phi->resultSSA);
              } else {
                emitScalarPhiCopy(operand, phi->resultSSA);
              }
            }
          }
        }
      } else {
        std::size_t offset = *manager.phiStartOffset;
        for (const auto &phi : merge->phis) {
          if (auto layout = manager.distributeLayout(*phi->type); layout.size) {
            offset = (offset + layout.alignment - 1) / layout.alignment *
                     layout.alignment;
            for (const auto &[operand, block] : phi->incoming) {
              if (source == block) {
                if (std::holds_alternative<Operand::SSA>(operand.operand)) {
                  const auto &sourceSSA =
                      std::get<Operand::SSA>(operand.operand);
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
            offset = (offset + layout.alignment - 1) / layout.alignment *
                     layout.alignment;
            for (const auto &[operand, block] : phi->incoming) {
              if (source == block) {
                if (phi->type->kind == llvmTypeKind::Array ||
                    phi->type->kind == llvmTypeKind::Struct) {
                  auto resultOffset = emitOperandOffset(phi->resultSSA);
                  for (std::size_t cursor = 0; cursor < layout.size;
                       cursor += layout.alignment) {
                    loadWithOffset(currentBlock->insts, offset + cursor,
                                   Register::t0, Register::sp,
                                   layout.alignment);
                    storeWithOffset(currentBlock->insts, resultOffset + cursor,
                                    Register::sp, Register::t0,
                                    layout.alignment);
                  }
                } else if (std::holds_alternative<Operand::SSA>(
                               operand.operand)) {
                  loadWithOffset(currentBlock->insts, offset, Register::t0,
                                 Register::sp);
                  storeResult(currentBlock->insts, phi->resultSSA,
                              Register::t0);
                } else {
                  emitScalarPhiCopy(operand, phi->resultSSA);
                }
              }
            }
            offset += layout.size;
          }
        }
      }
    }
    currentBlock->insts.emplace_back(std::make_unique<RV32IM_JInst>(
        generateBlockName(manager.currentFunction, merge)));
  }

  std::size_t getSizeOf(const TypeModule &type) const {
    return modules->layout(type).size;
  }

  std::size_t getAlignmentOf(const TypeModule &type) const {
    return modules->layout(type).alignment;
  }

  TypeLayout getLayoutOf(const TypeModule &type) const {
    return modules->layout(type);
  }

  void loadWithOffset(std::vector<std::unique_ptr<RV32IM_Inst>> &insts,
                      int offset, Register rd, Register rs1,
                      std::size_t alignment = 4) {
    if (alignment == 4) {
      if (offset >= -2048 && offset <= 2047) {
        if (rs1 == Register::sp && !insts.empty()) {
          if (auto *store = dynamic_cast<RV32IM_SwInst *>(insts.back().get());
              store && store->rs1 == rs1 && store->imm == offset) {
            if (store->rs2 != rd) {
              insts.emplace_back(
                  std::make_unique<RV32IM_MvInst>(rd, store->rs2));
            }
            return;
          }
        }
        insts.emplace_back(std::make_unique<RV32IM_LwInst>(rs1, offset, rd));
      } else {
        insts.emplace_back(
            std::make_unique<RV32IM_LiInst>(Register::t2, offset));
        insts.emplace_back(
            std::make_unique<RV32IM_AddInst>(rs1, Register::t2, Register::t2));
        insts.emplace_back(
            std::make_unique<RV32IM_LwInst>(Register::t2, 0, rd));
      }
    } else {
      if (offset >= -2048 && offset <= 2047) {
        insts.emplace_back(std::make_unique<RV32IM_LbuInst>(rs1, offset, rd));
      } else {
        insts.emplace_back(
            std::make_unique<RV32IM_LiInst>(Register::t2, offset));
        insts.emplace_back(
            std::make_unique<RV32IM_AddInst>(rs1, Register::t2, Register::t2));
        insts.emplace_back(
            std::make_unique<RV32IM_LbuInst>(Register::t2, 0, rd));
      }
    }
  }

  void storeWithOffset(std::vector<std::unique_ptr<RV32IM_Inst>> &insts,
                       int offset, Register rs1, Register rs2,
                       std::size_t alignment = 4) {
    if (alignment == 4) {
      if (offset >= -2048 && offset <= 2047) {
        insts.emplace_back(std::make_unique<RV32IM_SwInst>(rs1, rs2, offset));
      } else {
        insts.emplace_back(
            std::make_unique<RV32IM_LiInst>(Register::t2, offset));
        insts.emplace_back(
            std::make_unique<RV32IM_AddInst>(rs1, Register::t2, Register::t2));
        insts.emplace_back(
            std::make_unique<RV32IM_SwInst>(Register::t2, rs2, 0));
      }
    } else {
      if (offset >= -2048 && offset <= 2047) {
        insts.emplace_back(std::make_unique<RV32IM_SbInst>(rs1, rs2, offset));
      } else {
        insts.emplace_back(
            std::make_unique<RV32IM_LiInst>(Register::t2, offset));
        insts.emplace_back(
            std::make_unique<RV32IM_AddInst>(rs1, Register::t2, Register::t2));
        insts.emplace_back(
            std::make_unique<RV32IM_SbInst>(Register::t2, rs2, 0));
      }
    }
  }
  void storeResult(auto &insts, const Operand::SSA &result, Register rs) {
    if (manager.stackOffsetMap.contains(result.SSAName)) {
      storeWithOffset(insts, emitOperandOffset(result), Register::sp, rs);
    } else {
      auto rd = manager.registerMap.at(result.SSAName);
      if (rd != rs) {
        insts.emplace_back(std::make_unique<RV32IM_MvInst>(rd, rs));
      }
    }
  }
  void receiveParameter(auto &insts, const TypeModule &type, Register rs,
                        const Operand::SSA &parameterSSA) {
    switch (type.kind) {
    case llvmTypeKind::I32:
    case llvmTypeKind::I8:
    case llvmTypeKind::I1:
    case llvmTypeKind::Ptr: {
      storeResult(insts, parameterSSA, rs);
      break;
    }
    case llvmTypeKind::Array:
    case llvmTypeKind::Struct: {
      auto size = getSizeOf(type);
      auto alignment = getAlignmentOf(type);
      for (auto cursor = 0; cursor < size; cursor += alignment) {
        auto parameterOffset = emitOperandOffset(parameterSSA);
        loadWithOffset(insts, cursor, Register::t0, rs, alignment);
        storeWithOffset(insts, parameterOffset + cursor, Register::sp,
                        Register::t0, alignment);
      }
      break;
    }
    default:
      std::unreachable();
    }
  }

public:
  void generateWrapperMainFunction() {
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
    currentFunction->insts.emplace_back(std::make_unique<RV32IM_AddiInst>(
        Register::sp, frameSize, Register::sp));
    currentFunction->insts.emplace_back(std::make_unique<RV32IM_RetInst>());
  }
};

#pragma once

#include "AsmProgram.hpp"
#include "FrameManager.hpp"
#include "IRBaseVisitor.hpp"
#include "IRGenerator.hpp"
#include "RegisterManager.hpp"
#include <any>
#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

class CodeGenerator : public IRBaseVisitor {
private:
  IRModules *modules;
  AsmProgram *assemble;
  RV32IM_BasicBlock *currentBlock = nullptr;
  BasicBlock *phiSourceBlock = nullptr;
  FrameManager manager;
  const RegisterManager &registerManager;
  std::map<std::pair<BasicBlock *, BasicBlock *>, std::size_t>
      phiTransferStation;

public:
  CodeGenerator(AsmProgram &assemble, const RegisterManager &registerManager);
  // Emit the ABI entry point that calls the source program's main function.
  void generateWrapperMainFunction();

  std::any visitFunctionModule(FunctionModule *node) override;
  std::any visitBasicBlock(BasicBlock *node) override;
  std::any visitLoadInst(LoadInst *node) override;
  std::any visitStoreInst(StoreInst *node) override;
  std::any visitBinaryInst(BinaryInst *node) override;
  std::any visitICmpInst(ICmpInst *node) override;
  std::any visitCastInst(CastInst *node) override;
  std::any visitCallInst(CallInst *node) override;
  std::any visitGEPInst(GEPInst *node) override;
  std::any visitInsertValueInst(InsertValueInst *node) override;
  std::any visitExtractValueInst(ExtractValueInst *node) override;
  std::any visitBrInst(BrInst *node) override;
  std::any visitCondBrInst(CondBrInst *node) override;
  std::any visitReturnInst(ReturnInst *node) override;

private:
  // Reserve the global `main` symbol for the ABI wrapper.
  static std::string getAssemblyName(const std::string &name);
  std::string generateBlockName(const FunctionModule *function,
                                const BasicBlock *block) const;
  std::string generatePhiTransferStation(const FunctionModule *function,
                                         BasicBlock *source, BasicBlock *merge);

  void emitStackAddress(Register rd, std::size_t offset);
  void loadOperand(Register rd, const Operand &operand);
  std::size_t emitSSAOffset(const Operand::SSA &operand) const;
  Location emitSSALocation(const Operand::SSA &operand) const;

  void conservativePhiCopy(BasicBlock *source, BasicBlock *merge);
  void emitScalarPhiCopy(const Operand &src, const Operand::SSA &dst);
  void emitCopy(std::vector<std::unique_ptr<RV32IM_Inst>> &insts,
                const Location &source, const Location &target);
  // Consume the destination-to-source map and emit simultaneous assignments.
  void parallelCopy(std::unordered_map<Location, Location> &copies);
  void emitPhiAssemble(BasicBlock *source, BasicBlock *merge);

  std::size_t getSizeOf(const TypeModule &type) const;
  std::size_t getAlignmentOf(const TypeModule &type) const;
  TypeLayout getLayoutOf(const TypeModule &type) const;

  void loadWithOffset(std::vector<std::unique_ptr<RV32IM_Inst>> &insts,
                      int offset, Register rd, Register rs1,
                      std::size_t alignment = 4);
  void storeWithOffset(std::vector<std::unique_ptr<RV32IM_Inst>> &insts,
                       int offset, Register rs1, Register rs2,
                       std::size_t alignment = 4);
  void storeResult(std::vector<std::unique_ptr<RV32IM_Inst>> &insts,
                   const Operand::SSA &result, Register rs);
  void copyAggregate(std::vector<std::unique_ptr<RV32IM_Inst>> &insts,
                     const TypeModule &type, Register srcBase,
                     std::size_t srcOffset, Register dstBase,
                     std::size_t dstOffset);
  void receiveParameter(std::vector<std::unique_ptr<RV32IM_Inst>> &insts,
                        const TypeModule &type, Register rs,
                        const Operand::SSA &parameterSSA);
};

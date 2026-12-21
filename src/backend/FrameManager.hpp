#pragma once

#include "AsmProgram.hpp"
#include "IRBaseVisitor.hpp"
#include "IRGenerator.hpp"
#include "RegisterManager.hpp"
#include <any>
#include <cstddef>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>

enum class StackTag {
  StackAddr,
  StoredValue,
};

class FrameManager : public IRBaseVisitor {
private:
  IRModules *modules;
  const RegisterManager &registerManager;

public:
  std::unordered_map<std::string, std::pair<StackTag, std::size_t>>
      stackOffsetMap;
  std::unordered_map<std::string, Register> registerMap;
  std::unordered_map<BasicBlock *, ICmpInst *> branchComparisonTable;
  std::size_t currentOffset = 0;
  std::size_t frameSize = 0;
  std::optional<std::size_t> phiStartOffset = std::nullopt;
  std::size_t callSaveOffset = 0;
  FunctionModule *currentFunction = nullptr;

  FrameManager(const RegisterManager &registerManager);
  void clear();
  const RegisterSet &getSaveSet(CallInst *call) const;
  // Scalar stack slots occupy one word. Aggregates keep their IR layout.
  TypeLayout distributeLayout(const TypeModule &type) const;
  void alignUp(std::size_t alignment);
  std::any visitFunctionModule(FunctionModule *) override;
  std::any visitBasicBlock(BasicBlock *) override;
  std::any visitPhiInst(PhiInst *) override;
  std::any visitAllocaInst(AllocaInst *) override;
  std::any visitLoadInst(LoadInst *) override;
  std::any visitBinaryInst(BinaryInst *) override;
  std::any visitICmpInst(ICmpInst *) override;
  std::any visitCastInst(CastInst *) override;
  std::any visitCallInst(CallInst *) override;
  std::any visitGEPInst(GEPInst *) override;
  std::any visitInsertValueInst(InsertValueInst *) override;
  std::any visitExtractValueInst(ExtractValueInst *) override;
};

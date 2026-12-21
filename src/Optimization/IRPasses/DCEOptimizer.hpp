#pragma once

#include "IRBaseVisitor.hpp"
#include "IRGenerator.hpp"
#include <cstddef>
#include <queue>
#include <string>
#include <unordered_map>

class DCEOptimizer;

class DeadCodeEliminator : public IRBaseVisitor {
public:
  DeadCodeEliminator(DCEOptimizer *optimizer);
  std::any visitPhiInst(PhiInst *) override;
  std::any visitAllocaInst(AllocaInst *) override;
  std::any visitLoadInst(LoadInst *) override;
  std::any visitBinaryInst(BinaryInst *) override;
  std::any visitICmpInst(ICmpInst *) override;
  std::any visitCastInst(CastInst *) override;
  std::any visitGEPInst(GEPInst *) override;
  std::any visitInsertValueInst(InsertValueInst *) override;
  std::any visitExtractValueInst(ExtractValueInst *) override;

private:
  DCEOptimizer *optimizer;
  void removeUse(const std::string &name);
};

class DCEOptimizer : public IRBaseVisitor {
  friend class DeadCodeEliminator;

public:
  DCEOptimizer();
  std::any visitFunctionModule(FunctionModule *) override;
  std::any visitPhiInst(PhiInst *) override;
  std::any visitAllocaInst(AllocaInst *) override;
  std::any visitLoadInst(LoadInst *) override;
  std::any visitStoreInst(StoreInst *) override;
  std::any visitBinaryInst(BinaryInst *) override;
  std::any visitICmpInst(ICmpInst *) override;
  std::any visitCastInst(CastInst *) override;
  std::any visitCallInst(CallInst *) override;
  std::any visitGEPInst(GEPInst *) override;
  std::any visitInsertValueInst(InsertValueInst *) override;
  std::any visitExtractValueInst(ExtractValueInst *) override;
  std::any visitCondBrInst(CondBrInst *) override;
  std::any visitReturnInst(ReturnInst *) override;

private:
  std::unordered_map<std::string, Instruction *> instructionTable;
  std::unordered_map<std::string, std::size_t> useCount;
  std::queue<Instruction *> deadInsts;
  DeadCodeEliminator eliminator;
};

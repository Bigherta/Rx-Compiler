#pragma once

#include "IRBaseVisitor.hpp"
#include "IRGenerator.hpp"
#include <cstddef>
#include <queue>
#include <unordered_map>

class DCEOptimizer;

class DeadCodeEliminator : public IRBaseVisitor {
public:
  DeadCodeEliminator(auto *optimizer) : optimizer(optimizer) {}
  std::any visitPhiInst(PhiInst *) override;
  std::any visitAllocaInst(AllocaInst *) override;
  std::any visitLoadInst(LoadInst *) override;
  std::any visitBinaryInst(BinaryInst *) override;
  std::any visitICmpInst(ICmpInst *) override;
  std::any visitCastInst(CastInst *) override;
  std::any visitGEPInst(GEPInst *) override;
  std::any visitInsertvalueInst(InsertvalueInst *) override;
  std::any visitExtractvalueInst(ExtractvalueInst *) override;

private:
  DCEOptimizer *optimizer;
  void removeUse(const auto &name);
};

class DCEOptimizer : public IRBaseVisitor {
  friend class DeadCodeEliminator;

public:
  DCEOptimizer() : eliminator(this) {}
  std::any visitIRModules(IRModules *) override;
  std::any visitFunctionModule(FunctionModule *) override;
  std::any visitBasicBlock(BasicBlock *) override;
  std::any visitPhiInst(PhiInst *) override;
  std::any visitAllocaInst(AllocaInst *) override;
  std::any visitLoadInst(LoadInst *) override;
  std::any visitStoreInst(StoreInst *) override;
  std::any visitBinaryInst(BinaryInst *) override;
  std::any visitICmpInst(ICmpInst *) override;
  std::any visitCastInst(CastInst *) override;
  std::any visitCallInst(CallInst *) override;
  std::any visitGEPInst(GEPInst *) override;
  std::any visitInsertvalueInst(InsertvalueInst *) override;
  std::any visitExtractvalueInst(ExtractvalueInst *) override;
  std::any visitCondInst(CondInst *) override;
  std::any visitReturnInst(ReturnInst *) override;

private:
  std::unordered_map<std::string, Instruction *> instructionTable;
  std::unordered_map<std::string, std::size_t> useCount;
  std::queue<Instruction *> deadInsts;
  DeadCodeEliminator eliminator;
};

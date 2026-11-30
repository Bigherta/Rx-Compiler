#pragma once

#include "IRVisitor.hpp"

// Default visits do nothing and do not traverse children. Selective passes
// override only the nodes they need; IRVisitor remains the strict interface.
class IRBaseVisitor : public IRVisitor {
public:
  std::any visitIRModules(IRModules *) override { return {}; }

  std::any visitTypeModule(TypeModule *) override { return {}; }

  std::any visitStructModule(StructModule *) override { return {}; }

  std::any visitFunctionModule(FunctionModule *) override { return {}; }

  std::any visitBasicBlock(BasicBlock *) override { return {}; }

  std::any visitOperand(Operand *) override { return {}; }

  std::any visitPhiInst(PhiInst *) override { return {}; }

  std::any visitAllocaInst(AllocaInst *) override { return {}; }

  std::any visitLoadInst(LoadInst *) override { return {}; }

  std::any visitStoreInst(StoreInst *) override { return {}; }

  std::any visitBinaryInst(BinaryInst *) override { return {}; }

  std::any visitICmpInst(ICmpInst *) override { return {}; }

  std::any visitCastInst(CastInst *) override { return {}; }

  std::any visitCallInst(CallInst *) override { return {}; }

  std::any visitGEPInst(GEPInst *) override { return {}; }

  std::any visitInsertvalueInst(InsertvalueInst *) override { return {}; }

  std::any visitExtractvalueInst(ExtractvalueInst *) override { return {}; }

  std::any visitBrInst(BrInst *) override { return {}; }

  std::any visitCondInst(CondInst *) override { return {}; }

  std::any visitReturnInst(ReturnInst *) override { return {}; }
};

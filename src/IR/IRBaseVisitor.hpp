#pragma once

#include "IRVisitor.hpp"

// By default, visit each function's blocks in container order and walk the
// instructions in each block. All other visit methods do nothing.
class IRBaseVisitor : public IRVisitor {
public:
  std::any visitIRModules(IRModules *modules) override {
    for (const auto &function : modules->functions) {
      function->accept(this);
    }
    return {};
  }

  std::any visitTypeModule(TypeModule *) override { return {}; }

  std::any visitStructModule(StructModule *) override { return {}; }

  std::any visitFunctionModule(FunctionModule *function) override {
    for (const auto &[name, block] : function->basicBlocks) {
      block->accept(this);
    }
    return {};
  }

  std::any visitBasicBlock(BasicBlock *block) override {
    for (const auto &phi : block->phis) {
      phi->accept(this);
    }
    for (const auto &inst : block->insts) {
      inst->accept(this);
    }
    if (block->terminator) {
      block->terminator->accept(this);
    }
    return {};
  }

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

  std::any visitInsertValueInst(InsertValueInst *) override { return {}; }

  std::any visitExtractValueInst(ExtractValueInst *) override { return {}; }

  std::any visitBrInst(BrInst *) override { return {}; }

  std::any visitCondBrInst(CondBrInst *) override { return {}; }

  std::any visitReturnInst(ReturnInst *) override { return {}; }
};

#pragma once

#include "IRBaseVisitor.hpp"
#include "IRGenerator.hpp"
#include <any>
#include <string>
#include <unordered_map>

class DefCollector : public IRBaseVisitor {
public:
  explicit DefCollector(FunctionModule &function) { function.accept(this); }

  const Operand::SSA *getDefinition(Instruction *inst);
  BasicBlock *getDefBlock(const Operand::SSA &ssa) const;
  // Update an existing definition after moving its instruction.
  void updateDefBlock(const Operand::SSA &ssa, BasicBlock *block);

private:
  std::unordered_map<std::string, BasicBlock *> defBlock;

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
  std::any visitFunctionModule(FunctionModule *) override;
  std::any visitBasicBlock(BasicBlock *) override;
};

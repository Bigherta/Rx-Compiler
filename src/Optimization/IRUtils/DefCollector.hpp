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
  BasicBlock *getDefBlock(const Operand::SSA &ssa) const {
    auto it = definitions.find(ssa.SSAName);
    return it != definitions.end() ? it->second.block : nullptr;
  }
  Instruction *getDefInst(const Operand::SSA &ssa) const {
    auto it = definitions.find(ssa.SSAName);
    return it != definitions.end() ? it->second.inst : nullptr;
  }
  void updateDefBlock(const Operand::SSA &ssa, BasicBlock *block);

  void eraseDefinition(const Operand::SSA &ssa) {
    definitions.erase(ssa.SSAName);
  }
  bool isParameter(const Operand::SSA &ssa) const {
    auto it = definitions.find(ssa.SSAName);
    return it != definitions.end() && it->second.inst == nullptr;
  }

private:
  struct DefInfo {
    BasicBlock *block = nullptr;
    Instruction *inst = nullptr;
  };
  std::unordered_map<std::string, DefInfo> definitions;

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

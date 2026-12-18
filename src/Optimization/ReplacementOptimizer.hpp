#pragma once
#include "IRBaseVisitor.hpp"
#include "IRGenerator.hpp"
#include <any>
#include <bitset>
#include <string>
#include <unordered_map>

class ReplacementOptimizer : public IRBaseVisitor {
public:
  // Compress the acyclic chain of SSA replacements to its final value.
  static void resolveReplacement(
      Operand &operand, std::unordered_map<std::string, Operand> &replaceMap);

  std::any visitFunctionModule(FunctionModule *) override;
  std::any visitBasicBlock(BasicBlock *) override;
  std::any visitOperand(Operand *) override;
  std::any visitBinaryInst(BinaryInst *) override;
  std::any visitICmpInst(ICmpInst *) override;
  std::any visitCastInst(CastInst *) override;
  std::any visitReturnInst(ReturnInst *) override;
  std::any visitCallInst(CallInst *) override;
  std::any visitStoreInst(StoreInst *) override;
  std::any visitCondInst(CondInst *) override;
  std::any visitGEPInst(GEPInst *) override;
  std::any visitInsertvalueInst(InsertvalueInst *) override;
  std::any visitPhiInst(PhiInst *inst) override;

private:
  std::bitset<1> stateChanged;
  std::unordered_map<std::string, Operand> replaceMap;
  std::unordered_map<std::string, CastInst *> zextDefs;
  bool canBeReplaced(Operand &operand);
  void replace(Operand &operand);
  bool isConstant(Operand &operand);
  void registerReplaceMap(const std::string &ssaName, Operand operand);
};

#pragma once
#include "IRBaseVisitor.hpp"
#include "IRGenerator.hpp"
#include <any>
#include <bitset>
#include <unordered_map>
#include <utility>
#include <variant>

class ReplacementOptimizer : public IRBaseVisitor {
public:
  // Follow an acyclic SSA replacement chain and compress it to its final value.
  static void resolveReplacement(
      Operand &operand, std::unordered_map<std::string, Operand> &replaceMap);

  std::any visitIRModules(IRModules *) override;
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
  std::any visitPhiInst(PhiInst* inst) override;

private:
  std::bitset<1> stateChanged;
  std::unordered_map<std::string, Operand> replaceMap;
  std::unordered_map<std::string, CastInst *> zextDefs;
  bool canBeReplaced(Operand &operand) {
    return std::any_cast<bool>(visitOperand(&operand));
  }
  void replace(Operand &operand) {
    resolveReplacement(operand, replaceMap);
    stateChanged.set();
  }
  bool isConstant(Operand &operand) {
    return std::holds_alternative<Operand::Immediate>(operand.operand);
  }
  void registerReplaceMap(const std::string &ssaName, Operand operand) {
    if (replaceMap.contains(ssaName)) {
      return;
    }
    resolveReplacement(operand, replaceMap);
    if (const auto *ssa = std::get_if<Operand::SSA>(&operand.operand);
        ssa && ssa->SSAName == ssaName) {
      return;
    }
    replaceMap.emplace(ssaName, std::move(operand));
  }
};

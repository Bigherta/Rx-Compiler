#pragma once
#include "IRBaseVisitor.hpp"
#include "IRGenerator.hpp"
#include <any>
#include <unordered_map>
#include <variant>

class ConstantOptimizer : public IRBaseVisitor {
public:
  std::any visitIRModules(IRModules *) override;
  std::any visitFunctionModule(FunctionModule *) override;
  std::any visitBasicBlock(BasicBlock *) override;
  std::any visitOperand(Operand *) override;
  std::any visitBinaryInst(BinaryInst *) override;
  std::any visitICmpInst(ICmpInst *) override;
  std::any visitCastInst(CastInst *) override;
  std::any visitReturnInst(ReturnInst *) override;
private:
  std::unordered_map<std::string, Operand> replaceMap;
  bool canBeReplaced(Operand &operand) {
    return std::any_cast<bool>(visitOperand(&operand));
  }
  void replace(Operand &operand) {
    auto SSA = std::get<Operand::SSA>(operand.operand);
    operand.operand = replaceMap.at(SSA.SSAName).operand;
  }
  bool isConstant(Operand &operand) {
    return std::holds_alternative<Operand::Immediate>(operand.operand);
  }
  void registerReplaceMap(const std::string &ssaName,
                           Operand operand) {
    replaceMap.emplace(ssaName, operand);
  }
};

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

private:
  std::unordered_map<std::string, Operand::Immediate> constantMap;
  bool canBeFolded(Operand &operand) {
    return std::any_cast<bool>(visitOperand(&operand));
  }
  void replaceWithConstant(Operand &operand) {
    auto SSA = std::get<Operand::SSA>(operand.operand);
    operand.operand = constantMap.at(SSA.SSAName);
  }
  bool isConstant(Operand &operand) {
    return std::holds_alternative<Operand::Immediate>(operand.operand);
  }
  void registerConstantMap(const std::string &ssaName,
                           Operand::Immediate immediate) {
    constantMap.emplace(ssaName, immediate);
  }
};

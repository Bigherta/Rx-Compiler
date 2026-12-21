#pragma once
#include "IRBaseVisitor.hpp"
#include "IRGenerator.hpp"
#include <any>
#include <string>
#include <unordered_map>

class SSAReplacer;

class ReplaceOptimizer : public IRBaseVisitor {
public:
  std::any visitFunctionModule(FunctionModule *) override;
  std::any visitBinaryInst(BinaryInst *) override;
  std::any visitICmpInst(ICmpInst *) override;
  std::any visitCastInst(CastInst *) override;
  std::any visitPhiInst(PhiInst *inst) override;

private:
  std::unordered_map<std::string, Operand> replaceMap;
  std::unordered_map<std::string, CastInst *> zextDefs;
  void simplifyBlock(BasicBlock *block, SSAReplacer &replacer);
  bool isConstant(Operand &operand);
  void registerReplaceMap(const std::string &ssaName, Operand operand);
};

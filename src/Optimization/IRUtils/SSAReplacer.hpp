#pragma once

#include "IRBaseVisitor.hpp"
#include <any>
#include <string>
#include <unordered_map>

// Rewrite SSA uses only. The caller owns the map and decides when to visit IR.
class SSAReplacer : public IRBaseVisitor {
public:
  explicit SSAReplacer(std::unordered_map<std::string, Operand> &replacements)
      : replacements(replacements) {}
  bool changed() const { return didChange; }

  // Follow an acyclic replacement chain and compress it to its final value.
  static bool
  resolveReplacement(Operand &operand,
                     std::unordered_map<std::string, Operand> &replacements);

  std::any visitOperand(Operand *operand) override;
  std::any visitPhiInst(PhiInst *inst) override;
  std::any visitBinaryInst(BinaryInst *inst) override;
  std::any visitICmpInst(ICmpInst *inst) override;
  std::any visitCastInst(CastInst *inst) override;
  std::any visitCallInst(CallInst *inst) override;
  std::any visitLoadInst(LoadInst *inst) override;
  std::any visitStoreInst(StoreInst *inst) override;
  std::any visitGEPInst(GEPInst *inst) override;
  std::any visitInsertValueInst(InsertValueInst *inst) override;
  std::any visitExtractValueInst(ExtractValueInst *inst) override;
  std::any visitCondBrInst(CondBrInst *inst) override;
  std::any visitReturnInst(ReturnInst *inst) override;

private:
  std::unordered_map<std::string, Operand> &replacements;
  bool didChange = false;
  void replaceSSA(Operand::SSA &use);
};

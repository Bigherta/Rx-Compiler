#pragma once
#include "IRBaseVisitor.hpp"
#include "IRGenerator.hpp"
#include <any>
#include <cstddef>
#include <deque>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class Mem2RegReplacer : public IRBaseVisitor {
  std::unordered_map<std::string, Operand> &replacements;
  void replacePointer(Operand::SSA &ptr);

public:
  explicit Mem2RegReplacer(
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
  std::any visitInsertvalueInst(InsertvalueInst *inst) override;
  std::any visitCondInst(CondInst *inst) override;
  std::any visitReturnInst(ReturnInst *inst) override;
};

struct MemorySlot {
  AllocaInst *allocaInst;
  std::unordered_set<BasicBlock *> defBlocks;
  std::unordered_set<BasicBlock *> loadBeforeStoreBlocks;
  std::unordered_set<BasicBlock *> liveInBlocks;
  bool eligible = true;
  MemorySlot(AllocaInst *alloca);
};

class DominatorTreeBuilder {
public:
  std::deque<BasicBlock *> reversePostOrder;
  std::unordered_map<BasicBlock *, std::size_t> rpoIndex;
  std::unordered_map<BasicBlock *, std::optional<BasicBlock *>> idom;
  std::unordered_map<BasicBlock *, std::vector<BasicBlock *>> domChildren;
  std::unordered_map<BasicBlock *, std::unordered_set<BasicBlock *>>
      dominanceFrontier;
  DominatorTreeBuilder(FunctionModule &function);
};

class Mem2RegPromoter {
private:
  std::unordered_map<std::string, MemorySlot> slotMap;
  std::unordered_map<std::string, Operand> replacements;
  std::unordered_set<Instruction *> toErase;
  std::unordered_map<BasicBlock *, std::unordered_map<std::string, PhiInst *>>
      phiFor;
  std::unordered_map<std::string, std::deque<Operand>> valueStacks;
  void rename(BasicBlock *block, const DominatorTreeBuilder &builder);

public:
  // Promote eligible scalar slots to SSA after building the function's CFG.
  Mem2RegPromoter(FunctionModule *function);
  Mem2RegPromoter(FunctionModule *function,
                  const DominatorTreeBuilder &builder);
  auto getScalarAlloca(Instruction *inst) -> AllocaInst *;
};

class SlotChecker : public IRBaseVisitor {
  std::unordered_map<std::string, MemorySlot> &slotMap;
  BasicBlock *currentBlock = nullptr;
  void checkEligibility(const Operand &operand);

public:
  SlotChecker(std::unordered_map<std::string, MemorySlot> &slots);
  std::any visitBasicBlock(BasicBlock *) override;
  std::any visitPhiInst(PhiInst *) override;
  std::any visitLoadInst(LoadInst *) override;
  std::any visitStoreInst(StoreInst *) override;
  std::any visitBinaryInst(BinaryInst *) override;
  std::any visitICmpInst(ICmpInst *) override;
  std::any visitCastInst(CastInst *) override;
  std::any visitCallInst(CallInst *) override;
  std::any visitGEPInst(GEPInst *) override;
  std::any visitInsertvalueInst(InsertvalueInst *) override;
  std::any visitExtractvalueInst(ExtractvalueInst *) override;
  std::any visitCondInst(CondInst *) override;
  std::any visitReturnInst(ReturnInst *) override;
};

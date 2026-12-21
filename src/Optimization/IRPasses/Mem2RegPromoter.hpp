#pragma once
#include "IRBaseVisitor.hpp"
#include "IRGenerator.hpp"
#include <any>
#include <deque>
#include <string>
#include <unordered_map>
#include <unordered_set>

class DominatorTreeBuilder;

struct MemorySlot {
  AllocaInst *allocaInst;
  std::unordered_set<BasicBlock *> defBlocks;
  std::unordered_set<BasicBlock *> loadBeforeStoreBlocks;
  std::unordered_set<BasicBlock *> liveInBlocks;
  bool eligible = true;
  MemorySlot(AllocaInst *alloca);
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
  std::any visitInsertValueInst(InsertValueInst *) override;
  std::any visitExtractValueInst(ExtractValueInst *) override;
  std::any visitCondBrInst(CondBrInst *) override;
  std::any visitReturnInst(ReturnInst *) override;
};

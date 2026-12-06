#pragma once
#include "IRBaseVisitor.hpp"
#include "IRGenerator.hpp"
#include "ReplacementOptimizer.hpp"
#include <unordered_map>
#include <unordered_set>
#include <variant>

// Promoted i8/i32 loads can appear in value operands, never in SSA-only
// address or aggregate inputs.
class Mem2RegReplacer : public IRBaseVisitor {
  std::unordered_map<std::string, Operand> &replacements;

public:
  explicit Mem2RegReplacer(std::unordered_map<std::string, Operand> &replacements)
      : replacements(replacements) {}

  std::any visitFunctionModule(FunctionModule *function) override {
    for (auto &[name, block] : function->basicBlocks) {
      block->accept(this);
    }
    return {};
  }

  std::any visitBasicBlock(BasicBlock *block) override {
    for (auto &phi : block->phis) {
      phi->accept(this);
    }
    for (auto &inst : block->insts) {
      inst->accept(this);
    }
    block->terminator->accept(this);
    return {};
  }

  std::any visitOperand(Operand *operand) override {
    ReplacementOptimizer::resolveReplacement(*operand, replacements);
    return {};
  }

  std::any visitPhiInst(PhiInst *inst) override {
    for (auto &[value, predecessor] : inst->incoming) {
      value.accept(this);
    }
    return {};
  }

  std::any visitBinaryInst(BinaryInst *inst) override {
    inst->leftChild.accept(this);
    inst->rightChild.accept(this);
    return {};
  }

  std::any visitICmpInst(ICmpInst *inst) override {
    inst->leftChild.accept(this);
    inst->rightChild.accept(this);
    return {};
  }

  std::any visitCastInst(CastInst *inst) override {
    inst->castObj.accept(this);
    return {};
  }

  std::any visitCallInst(CallInst *inst) override {
    for (auto &[type, argument] : inst->params) {
      argument.accept(this);
    }
    return {};
  }

  std::any visitStoreInst(StoreInst *inst) override {
    inst->storeValue.accept(this);
    return {};
  }

  std::any visitGEPInst(GEPInst *inst) override {
    for (auto &index : inst->indexOfElements) {
      index.accept(this);
    }
    return {};
  }

  std::any visitInsertvalueInst(InsertvalueInst *inst) override {
    inst->newElementValue.accept(this);
    return {};
  }

  std::any visitCondInst(CondInst *inst) override {
    inst->cond.accept(this);
    return {};
  }

  std::any visitReturnInst(ReturnInst *inst) override {
    if (inst->returnValue) {
      inst->returnValue->accept(this);
    }
    return {};
  }
};

struct MemorySlot {
  AllocaInst *allocaInst;
  StoreInst *init = nullptr;
  std::vector<LoadInst *> loads;
  bool eligible = true;
  MemorySlot(AllocaInst *alloca) : allocaInst(alloca) {}
};

class Mem2RegPromoter : public IRBaseVisitor {
private:
  std::unordered_map<std::string, MemorySlot> slotMap;
  std::unordered_map<std::string, Operand> replacements;
  std::unordered_set<Instruction *> toErase;
  FunctionModule *currentFunction;
  BasicBlock *currentBlock;
  void checkEligibility(const Operand &operand) {
    if (std::holds_alternative<Operand::SSA>(operand.operand)) {
      const auto &name = std::get<Operand::SSA>(operand.operand).SSAName;
      auto iterator = slotMap.find(name);
      if (iterator != slotMap.end()) {
        iterator->second.eligible = false;
      }
    }
  }

public:
  std::any visitFunctionModule(FunctionModule *) override;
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

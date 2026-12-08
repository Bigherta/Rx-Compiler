#pragma once
#include "IRBaseVisitor.hpp"
#include "IRGenerator.hpp"
#include "ReplacementOptimizer.hpp"
#include <algorithm>
#include <cstddef>
#include <deque>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class Mem2RegReplacer : public IRBaseVisitor {
  std::unordered_map<std::string, Operand> &replacements;

public:
  explicit Mem2RegReplacer(
      std::unordered_map<std::string, Operand> &replacements)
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
  std::unordered_set<BasicBlock *> defBlocks;
  std::unordered_set<BasicBlock *> loadBeforeStoreBlocks;
  std::unordered_set<BasicBlock *> liveInBlocks;
  bool eligible = true;
  MemorySlot(AllocaInst *alloca) : allocaInst(alloca) {}
};

class DominatorTreeBuilder {
public:
  std::deque<BasicBlock *> reversePostOrder;
  std::unordered_map<BasicBlock *, std::size_t> rpoIndex;
  std::unordered_map<BasicBlock *, std::optional<BasicBlock *>> idom;
  std::unordered_map<BasicBlock *, std::vector<BasicBlock *>> domChildren;
  std::unordered_map<BasicBlock *, std::unordered_set<BasicBlock *>>
      dominanceFrontier;
  DominatorTreeBuilder(FunctionModule &function) {
    if (function.entry) {
      std::unordered_map<BasicBlock *, bool> visited;
      for (auto &[name, block] : function.basicBlocks) {
        visited.emplace(block.get(), false);
      }
      auto &order = reversePostOrder;
      auto dfs = [&](this auto &&self, BasicBlock *node) -> void {
        if (visited.at(node)) {
          return;
        }
        visited.at(node) = true;
        for (auto &successor : node->successors) {
          self(successor);
        }
        order.push_back(node);
      };
      dfs(function.entry);
      std::reverse(reversePostOrder.begin(), reversePostOrder.end());
      for (std::size_t i = 0; i < reversePostOrder.size(); ++i) {
        rpoIndex[reversePostOrder[i]] = i;
        domChildren.try_emplace(reversePostOrder[i]);
        dominanceFrontier.try_emplace(reversePostOrder[i]);
        if (reversePostOrder[i] == function.entry) {
          idom[reversePostOrder[i]] = function.entry;
        } else {
          idom[reversePostOrder[i]] = std::nullopt;
        }
      }
      auto intersect = [&](BasicBlock *leftBlock,
                           BasicBlock *rightBlock) -> BasicBlock * {
        while (leftBlock != rightBlock) {
          while (rpoIndex[leftBlock] > rpoIndex[rightBlock]) {
            leftBlock = *idom[leftBlock];
          }
          while (rpoIndex[leftBlock] < rpoIndex[rightBlock]) {
            rightBlock = *idom[rightBlock];
          }
        }
        return leftBlock;
      };
      while (true) {
        bool changed = false;
        for (auto &block : reversePostOrder) {
          if (block == function.entry) {
            continue;
          }
          std::optional<BasicBlock *> candidate = std::nullopt;
          for (auto &predecessor : block->predecessors) {
            if (!idom.at(predecessor)) {
              continue;
            } else if (!candidate) {
              candidate = predecessor;
            } else {
              candidate = intersect(*candidate, predecessor);
            }
          }
          if (candidate && candidate != idom.at(block)) {
            idom.at(block) = candidate;
            changed = true;
          }
        }
        if (!changed) {
          break;
        }
      }
      for (auto &block : reversePostOrder) {
        if (block != function.entry) {
          domChildren[*idom[block]].emplace_back(block);
        }
      }
      for (auto &block : reversePostOrder) {
        if (block->predecessors.size() < 2)
          continue;
        for (auto *pred : block->predecessors) {
          for (auto *runner = pred; runner != idom[block];
               runner = *idom[runner]) {
            dominanceFrontier[runner].insert(block);
          }
        }
      }
    }
  }
};

class Mem2RegPromoter {
private:
  std::unordered_map<std::string, MemorySlot> slotMap;
  std::unordered_map<std::string, Operand> replacements;
  std::unordered_set<Instruction *> toErase;
  std::unordered_map<BasicBlock *, std::unordered_map<std::string, PhiInst *>>
      phiFor;
  std::unordered_map<std::string, std::deque<Operand>> valueStacks;
  void rename(BasicBlock *block, DominatorTreeBuilder *builder) {
    std::deque<const std::string *> pushedList;
    auto push = [&](const std::string &name, const Operand &operand) {
      valueStacks[name].emplace_back(operand);
      pushedList.push_back(&name);
    };
    auto checkEligibility = [&](const std::string &name) {
      return slotMap.contains(name) && slotMap.at(name).eligible;
    };
    for (auto &[name, inst] : phiFor[block]) {
      push(name, inst->resultSSA);
    }
    for (auto &inst : block->insts) {
      if (auto *loadInst = dynamic_cast<LoadInst *>(inst.get());
          loadInst && checkEligibility(loadInst->ptrSSA.SSAName)) {
        const auto &topOperand = valueStacks[loadInst->ptrSSA.SSAName].back();
        replacements.emplace(loadInst->resultSSA.SSAName, topOperand);
        toErase.emplace(inst.get());
      } else if (auto *storeInst = dynamic_cast<StoreInst *>(inst.get());
                 storeInst && checkEligibility((storeInst->ptrSSA.SSAName))) {
        auto valueOperand = storeInst->storeValue;
        ReplacementOptimizer::resolveReplacement(valueOperand, replacements);
        push(storeInst->ptrSSA.SSAName, valueOperand);
        toErase.emplace(inst.get());
      }
    }
    for (auto &successor : block->successors) {
      for (auto &[name, inst] : phiFor[successor]) {
        inst->incoming.emplace_back(valueStacks[name].back(), block);
      }
    }
    for (auto &children : builder->domChildren[block]) {
      rename(children, builder);
    }
    for (auto &name : pushedList) {
      valueStacks.at(*name).pop_back();
    }
  }

public:
  Mem2RegPromoter(FunctionModule *);
  auto getScalarAlloca(Instruction *inst) -> AllocaInst * {
    auto *alloca = dynamic_cast<AllocaInst *>(inst);
    if (alloca && (alloca->allocaType->kind == llvmTypeKind::I32 ||
                   alloca->allocaType->kind == llvmTypeKind::I8)) {
      return alloca;
    }
    return nullptr;
  };
};

class SlotChecker : public IRBaseVisitor {
  std::unordered_map<std::string, MemorySlot> &slotMap;
  BasicBlock *currentBlock = nullptr;
  void checkEligibility(const Operand &operand) {
    if (const auto *ssa = std::get_if<Operand::SSA>(&operand.operand)) {
      auto slot = slotMap.find(ssa->SSAName);
      if (slot != slotMap.end()) {
        slot->second.eligible = false;
      }
    }
  }

public:
  SlotChecker(std::unordered_map<std::string, MemorySlot> &slots)
      : slotMap(slots) {}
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
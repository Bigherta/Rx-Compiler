#pragma once

#include "DefCollector.hpp"
#include "DominatorTreeBuilder.hpp"
#include "IRGenerator.hpp"
#include "LoopAnalysis.hpp"
#include <algorithm>
#include <utility>
#include <variant>
#include <vector>

class LICMOptimizer {
private:
  FunctionModule &function;
  const DominatorTreeBuilder &domTree;
  const LoopAnalysis &loopAnalysis;
  DefCollector &collector;
  static bool canFuseBranchComparison(const ICmpInst *icmp,
                                      const BasicBlock *block) {
    if (auto *cond = dynamic_cast<CondBrInst *>(block->terminator.get());
        cond && !block->insts.empty()) {
      if (block->insts.back().get() == icmp && icmp && icmp->hasSingleUse &&
          icmp->cmpType->kind == LLVMTypeKind::I32 &&
          cond->cond == Operand(icmp->resultPtr)) {
        return true;
      }
    }
    return false;
  }
  bool isInvariant(const Operand &operand, const Loop &loop) const {
    if (auto *ssa = std::get_if<Operand::SSA>(&operand.operand); !ssa) {
      return true;
    } else {
      auto def = collector.getDefBlock(*ssa);
      return def && !loop.blocks.contains(def);
    }
  }
  bool canHoist(const Instruction *inst, const Loop &loop) const {
    if (auto *castInst = dynamic_cast<const CastInst *>(inst)) {
      return isInvariant(castInst->castObj, loop);
    } else if (auto *gepInst = dynamic_cast<const GEPInst *>(inst)) {
      return isInvariant(gepInst->initialPtr, loop) &&
             std::ranges::all_of(gepInst->indexOfElements,
                                 [&](const Operand &index) {
                                   return isInvariant(index, loop);
                                 });
    } else if (auto *binaryInst = dynamic_cast<const BinaryInst *>(inst)) {
      switch (binaryInst->opKind) {
      case BinaryIntegerOperator::Add:
      case BinaryIntegerOperator::Sub:
      case BinaryIntegerOperator::Mul:
      case BinaryIntegerOperator::Shl:
      case BinaryIntegerOperator::LShr:
      case BinaryIntegerOperator::AShr:
      case BinaryIntegerOperator::And:
      case BinaryIntegerOperator::Or:
      case BinaryIntegerOperator::Xor:
        return isInvariant(binaryInst->leftChild, loop) &&
               isInvariant(binaryInst->rightChild, loop);
      case BinaryIntegerOperator::UDiv:
      case BinaryIntegerOperator::SDiv:
      case BinaryIntegerOperator::URem:
      case BinaryIntegerOperator::SRem:
        return false;
      }
    } else if (auto *icmpInst = dynamic_cast<const ICmpInst *>(inst)) {
      auto *block = collector.getDefBlock(icmpInst->resultPtr);
      return block && isInvariant(icmpInst->leftChild, loop) &&
             isInvariant(icmpInst->rightChild, loop) &&
             !canFuseBranchComparison(icmpInst, block);
    }
    return false;
  }
  bool hoistLoop(const Loop &loop) {
    if (loop.preheader == nullptr ||
        std::ranges::any_of(loop.blocks, [&](BasicBlock *block) {
          return std::ranges::any_of(block->insts, [](auto &inst) {
            return dynamic_cast<CallInst *>(inst.get());
          });
        }))
      return false;
    auto changed = false;
    for (auto *block : domTree.reversePostOrder) {
      if (!loop.blocks.contains(block))
        continue;
      for (auto &inst : block->insts) {
        if (!canHoist(inst.get(), loop))
          continue;
        auto *ssa = collector.getDefinition(inst.get());
        loop.preheader->insts.emplace_back(std::move(inst));
        collector.updateDefBlock(*ssa, loop.preheader);
        changed = true;
      }
      std::erase(block->insts, nullptr);
    }
    return changed;
  }

public:
  LICMOptimizer(FunctionModule &function, const DominatorTreeBuilder &domTree,
                const LoopAnalysis &loopAnalysis, DefCollector &collector);
  bool run() {
    auto changed = false;
    for (auto &loop : loopAnalysis.loops) {
      changed |= hoistLoop(loop);
    }
    return changed;
  }
};

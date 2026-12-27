#pragma once

#include "AliasAnalysis.hpp"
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
  AliasAnalysis alias;
  std::vector<StoreInst *> stores;
  static bool canFuseBranchComparison(const ICmpInst *icmp,
                                      const BasicBlock *block) {
    auto *cond = dynamic_cast<const CondBrInst *>(block->terminator.get());
    if (!cond || block->insts.empty() || block->insts.back().get() != icmp ||
        !icmp || !icmp->hasSingleUse || cond->cond != Operand(icmp->resultPtr))
      return false;
    if (icmp->cmpType->kind == LLVMTypeKind::I32)
      return true;
    auto isZero = [](const Operand &operand) {
      auto *imm = std::get_if<Operand::Immediate>(&operand.operand);
      return imm && imm->getValue() == 0;
    };
    return icmp->cmpType->kind == LLVMTypeKind::I8 &&
           (icmp->opKind == ICmpOperator::Eq ||
            icmp->opKind == ICmpOperator::Ne) &&
           (isZero(icmp->leftChild) || isZero(icmp->rightChild));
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
    } else if (auto *loadInst = dynamic_cast<const LoadInst *>(inst)) {
      return canHoistLoad(loadInst, loop);
    }
    return false;
  }
  bool isDereferenceable(const Operand::SSA &ptr, BasicBlock *at) const {
    auto *inst = collector.getDefInst(ptr);
    if (!inst)
      return collector.isParameter(ptr);
    if (auto *allocaInst = dynamic_cast<AllocaInst *>(inst)) {
      auto *block = collector.getDefBlock(ptr);
      if (block && domTree.dominates(block, at)) {
        return true;
      }
    } else if (auto *gepInst = dynamic_cast<GEPInst *>(inst)) {
      const auto &indices = gepInst->indexOfElements;
      const auto &type = gepInst->getObjType;
      if (type == nullptr)
        return false;
      if (indices.size() != 2)
        return false;
      if (indices[0] != 0)
        return false;
      if (type->kind != LLVMTypeKind::Struct &&
          type->kind != LLVMTypeKind::Array)
        return false;
      const auto *index = std::get_if<Operand::Immediate>(&indices[1].operand);
      if (index == nullptr)
        return false;
      if (type->kind == LLVMTypeKind::Array &&
          static_cast<uint32_t>(index->getValue()) >= *type->length)
        return false;
      return isDereferenceable(gepInst->initialPtr, at);
    }
    return false;
  }
  bool canHoistLoad(const LoadInst *load, const Loop &loop) const {
    if (!isInvariant(load->ptrSSA, loop)) {
      return false;
    }
    auto inHeader = collector.getDefBlock(load->resultSSA) == loop.header;
    auto safeToSpeculate =
        inHeader || isDereferenceable(load->ptrSSA, loop.preheader);
    if (!safeToSpeculate) {
      return false;
    }
    return std::none_of(stores.begin(), stores.end(), [&](auto &store) {
      return alias.mayAlias(store->ptrSSA, load->ptrSSA);
    });
  }
  bool hoistLoop(const Loop &loop) {
    stores.clear();
    if (loop.preheader == nullptr)
      return false;
    for (auto &block : loop.blocks) {
      for (auto &inst : block->insts) {
        if (dynamic_cast<CallInst *>(inst.get())) {
          return false;
        } else if (auto *storeInst = dynamic_cast<StoreInst *>(inst.get())) {
          stores.emplace_back(storeInst);
        }
      }
    }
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

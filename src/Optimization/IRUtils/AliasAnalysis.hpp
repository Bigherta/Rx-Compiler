#pragma once
#include "DefCollector.hpp"
#include "IRGenerator.hpp"
#include <cstddef>
#include <variant>

enum class MemoryKind { Stack, Heap, Unknown };

class AliasAnalysis {
private:
  const DefCollector &collector;

  struct MemoryInfo {
    MemoryKind kind = MemoryKind::Unknown;
    AllocaInst *allocaInst = nullptr;
  };

  bool areDisjointSubobjects(const Operand::SSA &lhs,
                             const Operand::SSA &rhs) const {
    const auto *left = dynamic_cast<const GEPInst *>(collector.getDefInst(lhs));
    const auto *right =
        dynamic_cast<const GEPInst *>(collector.getDefInst(rhs));
    // In nested GEPs, compare indices only within the same immediate parent.
    if (!left || !right ||
        left->initialPtr.SSAName != right->initialPtr.SSAName)
      return false;

    auto subobjectIndex = [](const GEPInst &gep) -> const Operand::Immediate * {
      const auto &type = gep.getObjType;
      const auto &indices = gep.indexOfElements;
      if (!type || indices.size() != 2 || indices[0] != 0)
        return nullptr;
      const auto *index = std::get_if<Operand::Immediate>(&indices[1].operand);
      if (type->kind == LLVMTypeKind::Struct && type->structName)
        return index;
      if (type->kind != LLVMTypeKind::Array || !type->length || !index)
        return nullptr;
      const int value = index->getValue();
      if (value < 0 || static_cast<std::size_t>(value) >= *type->length)
        return nullptr;
      return index;
    };
    const auto *i = subobjectIndex(*left);
    const auto *j = subobjectIndex(*right);
    return i && j && *left->getObjType == *right->getObjType &&
           i->getValue() != j->getValue();
  }

  MemoryInfo getMemoryInfo(const Operand::SSA &ptr) const {
    auto *inst = collector.getDefInst(ptr);
    if (!inst) {
      return {MemoryKind::Unknown, nullptr};
    }
    if (auto *allocaInst = dynamic_cast<AllocaInst *>(inst)) {
      return {MemoryKind::Stack, allocaInst};
    }
    if (auto *gepInst = dynamic_cast<GEPInst *>(inst)) {
      return getMemoryInfo(gepInst->initialPtr);
    }
    if (auto *callInst = dynamic_cast<CallInst *>(inst);
        callInst && callInst->calleeName == "__rx_alloc") {
      return {MemoryKind::Heap, nullptr};
    }
    if (auto *loadInst = dynamic_cast<LoadInst *>(inst);
        loadInst && loadInst->resultIsHeap) {
      return {MemoryKind::Heap, nullptr};
    }
    return {MemoryKind::Unknown, nullptr};
  }

public:
  explicit AliasAnalysis(const DefCollector &collector)
      : collector(collector) {}

  bool mayAlias(const Operand::SSA &lhs, const Operand::SSA &rhs) const {
    if (areDisjointSubobjects(lhs, rhs))
      return false;

    const MemoryInfo lhsInfo = getMemoryInfo(lhs);
    const MemoryInfo rhsInfo = getMemoryInfo(rhs);

    if (lhsInfo.kind == MemoryKind::Unknown ||
        rhsInfo.kind == MemoryKind::Unknown) {
      return true;
    }

    if (lhsInfo.kind == MemoryKind::Stack &&
        rhsInfo.kind == MemoryKind::Stack) {
      if (!lhsInfo.allocaInst || !rhsInfo.allocaInst) {
        return true;
      }
      return lhsInfo.allocaInst == rhsInfo.allocaInst;
    }

    if (lhsInfo.kind == MemoryKind::Heap && rhsInfo.kind == MemoryKind::Heap) {
      return true;
    }

    return false;
  }
};

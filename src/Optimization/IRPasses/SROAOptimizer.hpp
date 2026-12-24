#pragma once

#include "IRBaseVisitor.hpp"
#include "IRGenerator.hpp"
#include "SSAReplacer.hpp"
#include <any>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

struct AggregateSlot {
  AllocaInst *allocaInst;
  StructModule *structInfo;
  bool eligible = true;

  explicit AggregateSlot(AllocaInst *alloca, StructModule *module);
};

struct FieldPointer {
  std::string baseSSA;
  std::size_t fieldIndex;
};

class SROAOptimizer {
private:
  IRModules &modules;
  FunctionModule &function;

  std::unordered_map<std::string, AggregateSlot> slots;
  std::unordered_map<std::string, FieldPointer> fieldPointers;
  std::unordered_map<std::string, Operand> replacements;

  inline static std::size_t valueCounter = 0;
  inline static constexpr std::size_t maxEntryNum = 4;
  Operand::SSA getFieldSSA(const std::string &base, std::size_t index) const {
    return base + ".sroa." + std::to_string(index);
  }
  Operand::SSA generateLoadSSA() const {
    return "sroa.load." + std::to_string(valueCounter++);
  }
  Operand::SSA generateStoreSSA() const {
    return "sroa.store." + std::to_string(valueCounter++);
  }
  bool isCandidate(const AllocaInst &inst) const;
  
  void collectAllocas();
  void collectGEPs();
  void rejectPointer(const Operand &operand);
  void checkEligibility();
  void replace() {
    for (auto &[name, pointer] : fieldPointers) {
      auto &slot = slots.at(pointer.baseSSA);
      if (!slot.eligible) {
        continue;
      }
      replacements.emplace(name,
                           getFieldSSA(pointer.baseSSA, pointer.fieldIndex));
    }
    SSAReplacer replacer(replacements);
    function.accept(&replacer);
  }
  void rewriteInstructions() {
    auto splitAlloca = [&](AllocaInst *inst, BasicBlock *block) {
      auto &slot = slots.at(inst->ptrSSA.SSAName);
      for (std::size_t i = 0; i < slot.structInfo->fields.size(); ++i) {
        auto &field = slot.structInfo->fields[i];
        block->insts.emplace_back(
            std::make_unique<AllocaInst>(getFieldSSA(inst->ptrSSA.SSAName, i),
                                         std::make_unique<TypeModule>(*field)));
      }
    };

    auto splitLoad = [&](LoadInst *inst, BasicBlock *block) {
      auto &slot = slots.at(inst->ptrSSA.SSAName);
      std::string lastAggregate = "poison";
      for (std::size_t i = 0; i < slot.structInfo->fields.size(); ++i) {
        auto &field = slot.structInfo->fields[i];
        auto loadValue = generateLoadSSA();
        block->insts.emplace_back(std::make_unique<LoadInst>(
            std::make_unique<TypeModule>(*field),
            getFieldSSA(inst->ptrSSA.SSAName, i), loadValue));
        auto resultSSA = inst->resultSSA;
        if (i != slot.structInfo->fields.size() - 1) {
          resultSSA = generateLoadSSA();
        }
        block->insts.emplace_back(std::make_unique<InsertValueInst>(
            resultSSA, std::make_unique<TypeModule>(*inst->loadType),
            lastAggregate, std::make_unique<TypeModule>(*field), loadValue,
            std::vector{i}));
        lastAggregate = resultSSA.SSAName;
      }
    };

    auto splitStore = [&](StoreInst *inst, BasicBlock *block) {
      auto &slot = slots.at(inst->ptrSSA.SSAName);
      for (std::size_t i = 0; i < slot.structInfo->fields.size(); ++i) {
        auto &field = slot.structInfo->fields[i];
        auto storeValue = generateStoreSSA();
        block->insts.emplace_back(std::make_unique<ExtractValueInst>(
            std::make_unique<TypeModule>(*field), storeValue,
            std::make_unique<TypeModule>(*inst->storeType), inst->storeValue,
            std::vector{i}));
        block->insts.emplace_back(std::make_unique<StoreInst>(
            std::make_unique<TypeModule>(*field), storeValue,
            getFieldSSA(inst->ptrSSA.SSAName, i)));
      }
    };
    for (auto &[_, block] : function.basicBlocks) {
      auto originalInsts = std::exchange(block->insts, {});
      for (auto &inst : originalInsts) {
        if (auto *allocaInst = dynamic_cast<AllocaInst *>(inst.get())) {
          auto it = slots.find(allocaInst->ptrSSA.SSAName);
          if (it != slots.end() && it->second.eligible) {
            splitAlloca(allocaInst, block.get());
            continue;
          }
        } else if (auto *loadInst = dynamic_cast<LoadInst *>(inst.get())) {
          auto it = slots.find(loadInst->ptrSSA.SSAName);
          if (it != slots.end() && it->second.eligible) {
            splitLoad(loadInst, block.get());
            continue;
          }
        } else if (auto *storeInst = dynamic_cast<StoreInst *>(inst.get())) {
          auto it = slots.find(storeInst->ptrSSA.SSAName);
          if (it != slots.end() && it->second.eligible) {
            splitStore(storeInst, block.get());
            continue;
          }
        } else if (auto *gepInst = dynamic_cast<GEPInst *>(inst.get())) {
          if (replacements.contains(gepInst->resultPtr.SSAName))
            continue;
        }
        block->insts.emplace_back(std::move(inst));
      }
    }
  }

  struct SROASlotChecker : public IRBaseVisitor {
    SROAOptimizer *owner;

    explicit SROASlotChecker(SROAOptimizer *optimizer);
    std::any visitPhiInst(PhiInst *) override;
    std::any visitStoreInst(StoreInst *) override;
    std::any visitICmpInst(ICmpInst *) override;
    std::any visitCallInst(CallInst *) override;
    std::any visitGEPInst(GEPInst *) override;
    std::any visitInsertValueInst(InsertValueInst *) override;
    std::any visitReturnInst(ReturnInst *) override;
  };

public:
  SROAOptimizer(IRModules &modules, FunctionModule &function);
  static bool isStructEligible(StructModule *module) {
    const auto &fields = module->fields;
    if (fields.empty() || fields.size() > maxEntryNum) {
      return false;
    }
    for (const auto &field : fields) {
      if (field->kind != LLVMTypeKind::I32 && field->kind != LLVMTypeKind::I8) {
        return false;
      }
    }
    return true;
  }
};

class AggregateSimplifier {
private:
  const IRModules &modules;
  FunctionModule &function;

  std::unordered_map<std::string, const InsertValueInst *> insertDefs;
  std::unordered_map<std::string, const ExtractValueInst *> extractDefs;
  std::unordered_map<std::string, Operand> replacements;

  void collectDefinitions() {
    for (const auto &[_, block] : function.basicBlocks) {
      for (const auto &inst : block->insts) {
        if (const auto *insert =
                dynamic_cast<const InsertValueInst *>(inst.get())) {
          insertDefs.emplace(insert->resultPtr.SSAName, insert);
        } else if (const auto *extract =
                       dynamic_cast<const ExtractValueInst *>(inst.get())) {
          extractDefs.emplace(extract->resultPtr.SSAName, extract);
        }
      }
    }
  }

  std::optional<Operand> resolveExtract(const ExtractValueInst &inst) const {
    if (inst.indexOfElements.size() != 1)
      return std::nullopt;
    auto it = insertDefs.find(inst.aggregateValue.SSAName);
    while (it != insertDefs.end()) {
      auto *insert = it->second;
      if (insert->indexOfElements.size() != 1)
        return std::nullopt;
      if (insert->indexOfElements.front() == inst.indexOfElements.front()) {
        return insert->newElementValue;
      } else {
        it = insertDefs.find(insert->aggregatePtr.SSAName);
      }
    }
    return std::nullopt;
  }

  std::optional<Operand> resolveInsert(const InsertValueInst &inst) const {
    const auto &type = *inst.aggregateType;
    if (type.kind != LLVMTypeKind::Struct || !type.structName)
      return std::nullopt;
    const auto layout = modules.structModuleMap.find(*type.structName);
    if (layout == modules.structModuleMap.end())
      return std::nullopt;
    const auto fieldCount = layout->second->fields.size();

    const Operand::SSA *sourceAggregate = nullptr;
    std::unordered_set<std::size_t> coveredFields;
    auto *insert = &inst;
    while (true) {
      if (insert->indexOfElements.size() != 1 ||
          insert->aggregateType->structName != type.structName)
        return std::nullopt;

      // Walk backwards: only the last write to each field matters.
      const auto index = insert->indexOfElements.front();
      if (coveredFields.insert(index).second) {
        const auto *value =
            std::get_if<Operand::SSA>(&insert->newElementValue.operand);
        if (!value)
          return std::nullopt;
        auto it = extractDefs.find(value->SSAName);
        if (it == extractDefs.end())
          return std::nullopt;
        const auto &extract = *it->second;
        if (extract.aggregateType->structName != type.structName ||
            extract.indexOfElements != insert->indexOfElements ||
            extract.extractType->kind != insert->newElementType->kind ||
            index >= fieldCount ||
            (sourceAggregate &&
             sourceAggregate->SSAName != extract.aggregateValue.SSAName))
          return std::nullopt;
        sourceAggregate = &extract.aggregateValue;
        if (coveredFields.size() == fieldCount)
          return *sourceAggregate;
      }

      auto prev = insertDefs.find(insert->aggregatePtr.SSAName);
      if (prev == insertDefs.end())
        return std::nullopt;
      insert = prev->second;
    }
  }

  void replace() {
    for (const auto &[name, extract] : extractDefs) {
      if (auto replacement = resolveExtract(*extract)) {
        replacements.emplace(name, *replacement);
      }
    }
    for (const auto &[name, insert] : insertDefs) {
      if (auto replacement = resolveInsert(*insert)) {
        replacements.emplace(name, *replacement);
      }
    }
    SSAReplacer replacer(replacements);
    function.accept(&replacer);
  }

public:
  AggregateSimplifier(const IRModules &modules, FunctionModule &function)
      : modules(modules), function(function) {
    collectDefinitions();
    replace();
  }
};

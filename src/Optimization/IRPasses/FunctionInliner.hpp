#pragma once
#include "CallGraphBuilder.hpp"
#include "IRBaseVisitor.hpp"
#include "IRGenerator.hpp"
#include <cstddef>
class FunctionInliner {
private:
  struct InlineContext : public IRBaseVisitor {
    std::unordered_map<std::string, Operand> valueMap;
    std::unique_ptr<Instruction> cloned;
    std::size_t inlineId;
    std::size_t ssaCounter = 0;

    InlineContext(const FunctionModule &callee, const CallInst &call,
                  std::size_t inlineId)
        : inlineId(inlineId) {
      for (std::size_t i = 0; i < callee.paramTypes.size(); ++i) {
        valueMap.emplace(callee.paramTypes[i].second.SSAName,
                         call.params[i].second);
      }
    }

    Operand replace(const Operand &operand) const {
      if (auto *ssa = std::get_if<Operand::SSA>(&operand.operand);
          ssa && valueMap.contains(ssa->SSAName)) {
        return valueMap.at(ssa->SSAName);
      }
      return operand;
    }

    Operand::SSA define(const Operand::SSA &oldSSA) {
      Operand::SSA newSSA{"inline." + std::to_string(inlineId) + "." +
                          std::to_string(ssaCounter++)};
      valueMap.emplace(oldSSA.SSAName, newSSA);
      return newSSA;
    }

    std::any visitBinaryInst(BinaryInst *) override;

    std::any visitICmpInst(ICmpInst *) override;

    std::any visitCastInst(CastInst *) override;

    std::unique_ptr<Instruction> cloneInst(Instruction &inst);
  };

  inline static std::size_t inlineCounter = 0;

  CallGraph callGraph;

  static constexpr std::size_t maxInlineInsts = 20;

  bool canInline(const FunctionModule &callee) const;

  bool shouldInline(const FunctionModule &callee) const;

  FunctionModule *getInlineTarget(FunctionModule *caller,
                                  const CallInst &call) const;

  static bool isInlineSupportedType(const TypeModule &type) {
    return type.kind == LLVMTypeKind::I32 || type.kind == LLVMTypeKind::I8 ||
           type.kind == LLVMTypeKind::I1;
  }

  static bool isInlineSupportedInst(const Instruction &inst) {
    return dynamic_cast<const BinaryInst *>(&inst) ||
           dynamic_cast<const ICmpInst *>(&inst) ||
           dynamic_cast<const CastInst *>(&inst);
  }

public:
  explicit FunctionInliner(IRModules &modules) : callGraph(modules) {}

private:
  Operand inlineCall(const FunctionModule &callee, const CallInst &call,
                     std::vector<std::unique_ptr<Instruction>> &newInsts);

  bool inlineCalls(FunctionModule *caller);

public:
  bool run();
};
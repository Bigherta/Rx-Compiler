#include "FunctionInliner.hpp"
#include "IRGenerator.hpp"
#include "SSAReplacer.hpp"
#include <memory>

bool FunctionInliner::canInline(const FunctionModule &callee) const {
  // Conversative inline condition check.
  if (callee.state != FunctionState::Defined)
    return false;

  if (!callee.entry)
    return false;

  if (callee.basicBlocks.size() != 1)
    return false;

  if (!callee.entry->phis.empty())
    return false;

  auto *ret = dynamic_cast<ReturnInst *>(callee.entry->terminator.get());

  if (!ret || !ret->returnValue)
    return false;

  if (!isInlineSupportedType(*callee.returnType))
    return false;

  for (const auto &[type, name] : callee.paramTypes)
    if (!isInlineSupportedType(*type))
      return false;

  for (const auto &inst : callee.entry->insts)
    if (!isInlineSupportedInst(*inst))
      return false;

  return true;
}

bool FunctionInliner::shouldInline(const FunctionModule &callee) const {
  return callee.entry->insts.size() <= maxInlineInsts;
}

FunctionModule *FunctionInliner::getInlineTarget(FunctionModule *caller,
                                                 const CallInst &call) const {
  auto *callee = callGraph.getFunctionByName(call.calleeName);

  if (callGraph.sameSCC(caller, callee))
    return nullptr;

  return canInline(*callee) && shouldInline(*callee) ? callee : nullptr;
}

std::any FunctionInliner::InlineContext::visitBinaryInst(BinaryInst *inst) {
  auto left = replace(inst->leftChild);
  auto right = replace(inst->rightChild);
  auto result = define(inst->resultPtr);
  cloned = std::make_unique<BinaryInst>(
      inst->opKind, std::make_unique<TypeModule>(*inst->type), left, right,
      result);
  return {};
}

std::any FunctionInliner::InlineContext::visitICmpInst(ICmpInst *inst) {
  auto left = replace(inst->leftChild);
  auto right = replace(inst->rightChild);
  auto result = define(inst->resultPtr);
  cloned = std::make_unique<ICmpInst>(
      inst->opKind, std::make_unique<TypeModule>(*inst->cmpType), left, right,
      result);
  return {};
}

std::any FunctionInliner::InlineContext::visitCastInst(CastInst *inst) {
  auto object = replace(inst->castObj);
  auto result = define(inst->resultPtr);
  cloned = std::make_unique<CastInst>(
      inst->opKind, std::make_unique<TypeModule>(*inst->fromType),
      std::make_unique<TypeModule>(*inst->toType), object, result);
  return {};
}

std::unique_ptr<Instruction>
FunctionInliner::InlineContext::cloneInst(Instruction &inst) {
  inst.accept(this);
  return std::move(cloned);
}

Operand FunctionInliner::inlineCall(
    const FunctionModule &callee, const CallInst &call,
    std::vector<std::unique_ptr<Instruction>> &newInsts) {
  InlineContext context(callee, call, inlineCounter++);
  for (const auto &inst : callee.entry->insts) {
    newInsts.emplace_back(context.cloneInst(*inst));
  }
  const auto &ret = static_cast<const ReturnInst &>(*callee.entry->terminator);
  return context.replace(*ret.returnValue);
}

bool FunctionInliner::inlineCalls(FunctionModule *caller) {
  std::unordered_map<std::string, Operand> replacements;
  for (auto &[name, block] : caller->basicBlocks) {
    std::vector<std::unique_ptr<Instruction>> newInsts;
    newInsts.reserve(block->insts.size());
    for (auto &inst : block->insts) {
      auto *call = dynamic_cast<CallInst *>(inst.get());
      auto *callee = call ? getInlineTarget(caller, *call) : nullptr;
      if (!callee) {
        newInsts.emplace_back(std::move(inst));
        continue;
      }
      auto result = inlineCall(*callee, *call, newInsts);
      replacements.emplace(call->resultPtr->SSAName, std::move(result));
    }
    block->insts = std::move(newInsts);
  }
  if (replacements.empty())
    return false;
  SSAReplacer replacer(replacements);
  caller->accept(&replacer);
  return true;
}

bool FunctionInliner::run() {
  bool changed = false;

  for (const auto &component : callGraph.components) {
    for (auto *caller : component) {
      if (callGraph.nodes.at(caller).callees.empty())
        continue;
      changed |= inlineCalls(caller);
    }
  }

  return changed;
}

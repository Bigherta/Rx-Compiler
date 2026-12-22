#include "FunctionInliner.hpp"
#include "IRGenerator.hpp"
#include "SSAReplacer.hpp"
#include <memory>
#include <utility>
#include <variant>

FunctionInliner::FunctionInliner(IRModules &modules) : callGraph(modules) {}

bool FunctionInliner::isInlineSupportedType(const TypeModule &type) {
  return type.kind == LLVMTypeKind::I32 || type.kind == LLVMTypeKind::I8 ||
         type.kind == LLVMTypeKind::I1 || type.kind == LLVMTypeKind::Ptr;
}

bool FunctionInliner::isInlineSupportedInst(const Instruction &inst) {
  return dynamic_cast<const BinaryInst *>(&inst) ||
         dynamic_cast<const ICmpInst *>(&inst) ||
         dynamic_cast<const CastInst *>(&inst) ||
         dynamic_cast<const StoreInst *>(&inst) ||
         dynamic_cast<const LoadInst *>(&inst) ||
         dynamic_cast<const GEPInst *>(&inst);
}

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

FunctionInliner::InlineContext::InlineContext(const FunctionModule &callee,
                                              const CallInst &call,
                                              std::size_t inlineId)
    : inlineId(inlineId) {
  for (std::size_t i = 0; i < callee.paramTypes.size(); ++i) {
    valueMap.emplace(callee.paramTypes[i].second.SSAName,
                     call.params[i].second);
  }
}

Operand FunctionInliner::InlineContext::replace(const Operand &operand) const {
  if (auto *ssa = std::get_if<Operand::SSA>(&operand.operand);
      ssa && valueMap.contains(ssa->SSAName)) {
    return valueMap.at(ssa->SSAName);
  }
  return operand;
}

Operand::SSA FunctionInliner::InlineContext::replaceAddress(
    const Operand::SSA &address) const {
  if (valueMap.contains(address.SSAName)) {
    if (auto *ssa =
            std::get_if<Operand::SSA>(&valueMap.at(address.SSAName).operand))
      return *ssa;
  }
  return address;
}

void FunctionInliner::InlineContext::defineSSA(const Operand::SSA &oldSSA) {
  Operand::SSA newSSA{"inline." + std::to_string(inlineId) + "." +
                      std::to_string(ssaCounter++)};
  valueMap.emplace(oldSSA.SSAName, newSSA);
}
void FunctionInliner::InlineContext::defineBlock(BasicBlock &oldBlock,
                                                 FunctionModule &caller) {
  auto name = "inline.bb." + std::to_string(inlineId) + "." +
              std::to_string(blockCounter++);
  auto [it, inserted] =
      caller.basicBlocks.emplace(name, std::make_unique<BasicBlock>(name));
  blockMap.emplace(&oldBlock, it->second.get());
}

FunctionInliner::InlineContext::prepareScanner::prepareScanner(
    InlineContext *ctx, FunctionModule *caller)
    : context(ctx), caller(caller) {}

std::any FunctionInliner::InlineContext::prepareScanner::visitBasicBlock(
    BasicBlock *block) {
  if (!context->blockMap.contains(block)) {
    context->defineBlock(*block, *caller);
  }
  for (auto &phi : block->phis) {
    phi->accept(this);
  }
  for (auto &inst : block->insts) {
    inst->accept(this);
  }
  return {};
}

std::any FunctionInliner::InlineContext::prepareScanner::visitBinaryInst(
    BinaryInst *inst) {
  context->defineSSA(inst->resultPtr);
  return {};
}

std::any
FunctionInliner::InlineContext::prepareScanner::visitICmpInst(ICmpInst *inst) {
  context->defineSSA(inst->resultPtr);
  return {};
}

std::any
FunctionInliner::InlineContext::prepareScanner::visitCastInst(CastInst *inst) {
  context->defineSSA(inst->resultPtr);
  return {};
}

std::any
FunctionInliner::InlineContext::prepareScanner::visitLoadInst(LoadInst *inst) {
  context->defineSSA(inst->resultSSA);
  return {};
}

std::any
FunctionInliner::InlineContext::prepareScanner::visitGEPInst(GEPInst *inst) {
  context->defineSSA(inst->resultPtr);
  return {};
}

std::any
FunctionInliner::InlineContext::prepareScanner::visitPhiInst(PhiInst *inst) {
  context->defineSSA(inst->resultSSA);
  return {};
}

void FunctionInliner::InlineContext::prepare(FunctionModule &caller,
                                             FunctionModule &callee,
                                             BasicBlock *currentBlock) {
  blockMap.emplace(callee.entry, currentBlock);
  prepareScanner scanner(this, &caller);
  callee.accept(&scanner);
}

std::any FunctionInliner::InlineContext::visitBinaryInst(BinaryInst *inst) {
  auto left = replace(inst->leftChild);
  auto right = replace(inst->rightChild);
  auto result = valueMap.at(inst->resultPtr.SSAName);
  cloned = std::make_unique<BinaryInst>(
      inst->opKind, std::make_unique<TypeModule>(*inst->type), left, right,
      result);
  return {};
}

std::any FunctionInliner::InlineContext::visitICmpInst(ICmpInst *inst) {
  auto left = replace(inst->leftChild);
  auto right = replace(inst->rightChild);
  auto result = valueMap.at(inst->resultPtr.SSAName);
  cloned = std::make_unique<ICmpInst>(
      inst->opKind, std::make_unique<TypeModule>(*inst->cmpType), left, right,
      result);
  return {};
}

std::any FunctionInliner::InlineContext::visitCastInst(CastInst *inst) {
  auto object = replace(inst->castObj);
  auto result = valueMap.at(inst->resultPtr.SSAName);
  cloned = std::make_unique<CastInst>(
      inst->opKind, std::make_unique<TypeModule>(*inst->fromType),
      std::make_unique<TypeModule>(*inst->toType), object, result);
  return {};
}

std::any FunctionInliner::InlineContext::visitLoadInst(LoadInst *inst) {
  auto ptr = replaceAddress(inst->ptrSSA);
  auto result = valueMap.at(inst->resultSSA.SSAName);
  cloned = std::make_unique<LoadInst>(
      std::make_unique<TypeModule>(*inst->loadType), ptr, result);
  return {};
}

std::any FunctionInliner::InlineContext::visitStoreInst(StoreInst *inst) {
  auto ptr = replaceAddress(inst->ptrSSA);
  auto value = replace(inst->storeValue);
  cloned = std::make_unique<StoreInst>(
      std::make_unique<TypeModule>(*inst->storeType), value, ptr);
  return {};
}

std::any FunctionInliner::InlineContext::visitGEPInst(GEPInst *inst) {
  auto initial = replaceAddress(inst->initialPtr);
  std::vector<Operand> indices;
  indices.reserve(inst->indexOfElements.size());
  for (const auto &index : inst->indexOfElements)
    indices.emplace_back(replace(index));
  auto result = valueMap.at(inst->resultPtr.SSAName);
  cloned = std::make_unique<GEPInst>(
      result, std::make_unique<TypeModule>(*inst->getObjType), initial,
      std::move(indices));
  return {};
}

std::any FunctionInliner::InlineContext::visitBrInst(BrInst *inst) {
  clonedTerminator = std::make_unique<BrInst>(blockMap.at(inst->jumpTarget));
  return {};
}
std::any FunctionInliner::InlineContext::visitCondBrInst(CondBrInst *inst) {
  auto cond = replace(inst->cond);
  clonedTerminator = std::make_unique<CondBrInst>(
      cond, blockMap.at(inst->trueTarget), blockMap.at(inst->falseTarget));
  return {};
}

std::unique_ptr<Instruction>
FunctionInliner::InlineContext::cloneInst(Instruction &inst) {
  inst.accept(this);
  return std::move(cloned);
}

std::unique_ptr<Terminator>
FunctionInliner::InlineContext::cloneTerminator(Terminator &terminator) {
  terminator.accept(this);
  return std::move(clonedTerminator);
}

FunctionInliner::InlineResult
FunctionInliner::inlineCall(FunctionModule &caller, FunctionModule &callee,
                            const CallInst &call, BasicBlock *currentBlock) {
  InlineContext context(callee, call, inlineCounter++);
  context.prepare(caller, callee, currentBlock);
  std::optional<InlineResult> result;
  for (auto &[name, block] : callee.basicBlocks) {
    auto &mappedBlock = context.blockMap.at(block.get());
    for (auto &inst : block->insts) {
      mappedBlock->insts.emplace_back(context.cloneInst(*inst));
    }
    if (auto *ret = dynamic_cast<ReturnInst *>(block->terminator.get())) {
      result = InlineResult{mappedBlock, context.replace(*ret->returnValue)};
    } else {
      mappedBlock->terminator = context.cloneTerminator(*block->terminator);
    }
  }
  return result.value();
}

bool FunctionInliner::inlineCalls(FunctionModule *caller) {
  std::unordered_map<std::string, Operand> replacements;
  std::vector<BasicBlock *> originalBlocks;
  originalBlocks.reserve(caller->basicBlocks.size());
  for (auto &[name, originalBlock] : caller->basicBlocks) {
    originalBlocks.emplace_back(originalBlock.get());
  }
  for (auto &block : originalBlocks) {
    auto originalInsts = std::exchange(block->insts, {});
    auto originalTerminator = std::move(block->terminator);
    BasicBlock *currentBlock = block;
    currentBlock->insts.reserve(originalInsts.size());
    for (auto &inst : originalInsts) {
      if (auto *call = dynamic_cast<CallInst *>(inst.get())) {
        auto *target = getInlineTarget(caller, *call);
        if (target) {
          auto result = inlineCall(*caller, *target, *call, currentBlock);
          replacements.emplace(call->resultPtr->SSAName,
                               std::move(result.returnValue));
          currentBlock = result.exitBlock;
        } else {
          currentBlock->insts.emplace_back(std::move(inst));
        }
      } else {
        currentBlock->insts.emplace_back(std::move(inst));
      }
    }
    currentBlock->terminator = std::move(originalTerminator);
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

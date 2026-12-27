#include "FunctionInliner.hpp"
#include "CFGBuilder.hpp"
#include "IRGenerator.hpp"
#include "SROAOptimizer.hpp"
#include "SSAReplacer.hpp"
#include <algorithm>
#include <memory>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

FunctionInliner::FunctionInliner(IRModules &modules)
    : modules(modules), callGraph(modules) {}

// With a single conditional branch in a reachable CFG, a second predecessor
// of the branch block implies a backedge.
bool FunctionInliner::isSimpleLoop(const FunctionModule &fn) {
  bool foundHeader = false;
  for (const auto &[_, block] : fn.basicBlocks) {
    if (!dynamic_cast<const CondBrInst *>(block->terminator.get()))
      continue;
    if (foundHeader || block->phis.size() < 2 || block->predecessors.size() < 2)
      return false;
    foundHeader = true;
  }
  return foundHeader;
}

bool FunctionInliner::hasSimpleParameterUses(const FunctionModule &fn) {
  // Require a use of every parameter as a comparison operand or GEP base.
  // Unused arguments can still cost stack transfers. Direct loads and stores
  // can become scalar SSA operations after inlining and Mem2Reg.
  std::unordered_set<std::string_view> remaining;
  for (const auto &[_, param] : fn.paramTypes)
    remaining.insert(param.SSAName);
  for (const auto &[_, block] : fn.basicBlocks) {
    for (const auto &inst : block->insts) {
      if (dynamic_cast<const StoreInst *>(inst.get()))
        return false;
      if (auto *load = dynamic_cast<const LoadInst *>(inst.get())) {
        for (const auto &[_, param] : fn.paramTypes)
          if (param.SSAName == load->ptrSSA.SSAName)
            return false;
      } else if (auto *gep = dynamic_cast<const GEPInst *>(inst.get())) {
        remaining.erase(gep->initialPtr.SSAName);
      } else if (auto *cmp = dynamic_cast<const ICmpInst *>(inst.get())) {
        for (auto *arg : {&cmp->leftChild, &cmp->rightChild})
          if (auto *ssa = std::get_if<Operand::SSA>(&arg->operand))
            remaining.erase(ssa->SSAName);
      }
    }
  }
  return remaining.empty();
}

bool FunctionInliner::isInlineSupportedType(const TypeModule &type) const {
  if (type.kind == LLVMTypeKind::I32 || type.kind == LLVMTypeKind::I8 ||
      type.kind == LLVMTypeKind::I1 || type.kind == LLVMTypeKind::Ptr)
    return true;
  if (type.kind == LLVMTypeKind::Struct) {
    return SROAOptimizer::isStructEligible(
        modules.structModuleMap.at(type.structName.value()));
  }
  return false;
}

bool FunctionInliner::isInlineSupportedInst(const Instruction &inst) const {
  if (dynamic_cast<const BinaryInst *>(&inst) ||
      dynamic_cast<const ICmpInst *>(&inst) ||
      dynamic_cast<const CastInst *>(&inst) ||
      dynamic_cast<const StoreInst *>(&inst) ||
      dynamic_cast<const LoadInst *>(&inst) ||
      dynamic_cast<const GEPInst *>(&inst))
    return true;
  if (auto *aggregateOp = dynamic_cast<const InsertValueInst *>(&inst)) {
    if (aggregateOp->indexOfElements.size() != 1)
      return false;
    if (aggregateOp->aggregateType->kind != LLVMTypeKind::Struct)
      return false;
    return SROAOptimizer::isStructEligible(modules.structModuleMap.at(
        aggregateOp->aggregateType->structName.value()));
  }
  if (auto *aggregateOp = dynamic_cast<const ExtractValueInst *>(&inst)) {
    if (aggregateOp->indexOfElements.size() != 1)
      return false;
    if (aggregateOp->aggregateType->kind != LLVMTypeKind::Struct)
      return false;
    return SROAOptimizer::isStructEligible(modules.structModuleMap.at(
        aggregateOp->aggregateType->structName.value()));
  }
  return false;
}

bool FunctionInliner::canInline(const FunctionModule &callee) const {
  // Conversative inline condition check.
  if (callee.state != FunctionState::Defined)
    return false;

  if (!callee.entry)
    return false;

  if (callee.basicBlocks.size() > maxInlineBlocks)
    return false;

  if (!isInlineSupportedType(*callee.returnType))
    return false;

  for (const auto &[type, name] : callee.paramTypes)
    if (!isInlineSupportedType(*type))
      return false;

  bool hasReturn = false;
  for (auto &[_, block] : callee.basicBlocks) {
    for (const auto &inst : block->insts)
      if (!isInlineSupportedInst(*inst))
        return false;

    const auto *term = block->terminator.get();
    if (auto *ret = dynamic_cast<const ReturnInst *>(term)) {
      if (!ret->returnValue)
        return false;
      hasReturn = true;
    }
  }
  return hasReturn;
}

FunctionInliner::InlineCost
FunctionInliner::estimateCost(const FunctionModule &callee) {
  InlineCost cost;
  for (const auto &[_, block] : callee.basicBlocks) {
    cost.instructions += block->insts.size();
    if (!cost.hasAggregateOps) {
      cost.hasAggregateOps =
          std::ranges::any_of(block->insts, [](const auto &inst) {
            return dynamic_cast<const InsertValueInst *>(inst.get()) ||
                   dynamic_cast<const ExtractValueInst *>(inst.get());
          });
    }
  }
  cost.lowBenefitLoop = cost.instructions <= maxInlineInsts &&
                        isSimpleLoop(callee) && hasSimpleParameterUses(callee);
  return cost;
}

bool FunctionInliner::shouldInline(const InlineCost &cost, const CallInst &call,
                                   bool smallWrapper) const {
  if (cost.instructions > maxInlineInsts)
    return false;
  return smallWrapper || !cost.lowBenefitLoop ||
         std::ranges::any_of(call.params, [](const auto &arg) {
           return std::holds_alternative<Operand::Immediate>(
               arg.second.operand);
         });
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

Operand::SSA
FunctionInliner::InlineContext::replaceSSA(const Operand::SSA &ssa) const {
  if (valueMap.contains(ssa.SSAName)) {
    if (auto *replacement =
            std::get_if<Operand::SSA>(&valueMap.at(ssa.SSAName).operand))
      return *replacement;
  }
  return ssa;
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
    : owner(ctx), caller(caller) {}

std::any FunctionInliner::InlineContext::prepareScanner::visitBasicBlock(
    BasicBlock *block) {
  if (!owner->blockMap.contains(block)) {
    owner->defineBlock(*block, *caller);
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
  owner->defineSSA(inst->resultPtr);
  return {};
}

std::any
FunctionInliner::InlineContext::prepareScanner::visitICmpInst(ICmpInst *inst) {
  owner->defineSSA(inst->resultPtr);
  return {};
}

std::any
FunctionInliner::InlineContext::prepareScanner::visitCastInst(CastInst *inst) {
  owner->defineSSA(inst->resultPtr);
  return {};
}

std::any
FunctionInliner::InlineContext::prepareScanner::visitLoadInst(LoadInst *inst) {
  owner->defineSSA(inst->resultSSA);
  return {};
}

std::any
FunctionInliner::InlineContext::prepareScanner::visitGEPInst(GEPInst *inst) {
  owner->defineSSA(inst->resultPtr);
  return {};
}

std::any
FunctionInliner::InlineContext::prepareScanner::visitPhiInst(PhiInst *inst) {
  owner->defineSSA(inst->resultSSA);
  return {};
}

std::any FunctionInliner::InlineContext::prepareScanner::visitInsertValueInst(
    InsertValueInst *inst) {
  owner->defineSSA(inst->resultPtr);
  return {};
}

std::any FunctionInliner::InlineContext::prepareScanner::visitExtractValueInst(
    ExtractValueInst *inst) {
  owner->defineSSA(inst->resultPtr);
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
  auto &result = valueMap.at(inst->resultPtr.SSAName);
  cloned = std::make_unique<BinaryInst>(
      inst->opKind, std::make_unique<TypeModule>(*inst->type), left, right,
      result);
  return {};
}

std::any FunctionInliner::InlineContext::visitICmpInst(ICmpInst *inst) {
  auto left = replace(inst->leftChild);
  auto right = replace(inst->rightChild);
  auto &result = valueMap.at(inst->resultPtr.SSAName);
  cloned = std::make_unique<ICmpInst>(
      inst->opKind, std::make_unique<TypeModule>(*inst->cmpType), left, right,
      result);
  return {};
}

std::any FunctionInliner::InlineContext::visitCastInst(CastInst *inst) {
  auto object = replace(inst->castObj);
  auto &result = valueMap.at(inst->resultPtr.SSAName);
  cloned = std::make_unique<CastInst>(
      inst->opKind, std::make_unique<TypeModule>(*inst->fromType),
      std::make_unique<TypeModule>(*inst->toType), object, result);
  return {};
}

std::any FunctionInliner::InlineContext::visitLoadInst(LoadInst *inst) {
  auto ptr = replaceSSA(inst->ptrSSA);
  auto &result = valueMap.at(inst->resultSSA.SSAName);
  cloned =
      std::make_unique<LoadInst>(std::make_unique<TypeModule>(*inst->loadType),
                                 ptr, result, inst->resultIsHeap);
  return {};
}

std::any FunctionInliner::InlineContext::visitStoreInst(StoreInst *inst) {
  auto ptr = replaceSSA(inst->ptrSSA);
  auto value = replace(inst->storeValue);
  cloned = std::make_unique<StoreInst>(
      std::make_unique<TypeModule>(*inst->storeType), value, ptr);
  return {};
}

std::any FunctionInliner::InlineContext::visitGEPInst(GEPInst *inst) {
  auto initial = replaceSSA(inst->initialPtr);
  std::vector<Operand> indices;
  indices.reserve(inst->indexOfElements.size());
  for (const auto &index : inst->indexOfElements)
    indices.emplace_back(replace(index));
  auto &result = valueMap.at(inst->resultPtr.SSAName);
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

std::any FunctionInliner::InlineContext::visitPhiInst(PhiInst *inst) {
  auto &result = valueMap.at(inst->resultSSA.SSAName);
  std::vector<std::pair<Operand, BasicBlock *>> clonedIncoming;
  clonedIncoming.reserve(inst->incoming.size());
  for (auto &[operand, block] : inst->incoming) {
    clonedIncoming.emplace_back(
        std::pair{replace(operand), blockMap.at(block)});
  }
  clonedPhi = std::make_unique<PhiInst>(
      result, std::make_unique<TypeModule>(*inst->type),
      std::move(clonedIncoming));
  return {};
}

std::any
FunctionInliner::InlineContext::visitInsertValueInst(InsertValueInst *inst) {
  auto &result = valueMap.at(inst->resultPtr.SSAName);
  auto indices = inst->indexOfElements;
  cloned = std::make_unique<InsertValueInst>(
      result, std::make_unique<TypeModule>(*inst->aggregateType),
      replaceSSA(inst->aggregatePtr),
      std::make_unique<TypeModule>(*inst->newElementType),
      replace(inst->newElementValue), std::move(indices));
  return {};
}

std::any
FunctionInliner::InlineContext::visitExtractValueInst(ExtractValueInst *inst) {
  auto &result = valueMap.at(inst->resultPtr.SSAName);
  auto indices = inst->indexOfElements;
  cloned = std::make_unique<ExtractValueInst>(
      std::make_unique<TypeModule>(*inst->extractType), result,
      std::make_unique<TypeModule>(*inst->aggregateType),
      replaceSSA(inst->aggregateValue), std::move(indices));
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

std::unique_ptr<PhiInst>
FunctionInliner::InlineContext::clonePhi(PhiInst &inst) {
  inst.accept(this);
  return std::move(clonedPhi);
}

FunctionInliner::InlineResult
FunctionInliner::inlineCall(FunctionModule &caller, FunctionModule &callee,
                            const CallInst &call, BasicBlock *currentBlock) {
  InlineContext context(callee, call, inlineCounter++);
  context.prepare(caller, callee, currentBlock);
  std::vector<std::pair<Operand, BasicBlock *>> exitIncoming;
  for (auto &[_, block] : callee.basicBlocks) {
    auto &mappedBlock = context.blockMap.at(block.get());
    for (auto &phi : block->phis) {
      mappedBlock->phis.emplace_back(context.clonePhi(*phi));
    }
    for (auto &inst : block->insts) {
      mappedBlock->insts.emplace_back(context.cloneInst(*inst));
    }
    if (auto *ret = dynamic_cast<ReturnInst *>(block->terminator.get())) {
      exitIncoming.emplace_back(context.replace(*ret->returnValue),
                                mappedBlock);
    } else {
      mappedBlock->terminator = context.cloneTerminator(*block->terminator);
    }
  }

  // A single return block can hold the caller's continuation directly.
  if (exitIncoming.size() == 1) {
    auto &[value, block] = exitIncoming.front();
    return {block, std::move(value)};
  }

  auto exitName = "inline.exit." + std::to_string(context.inlineId) + "." +
                  std::to_string(blockCounter++);
  auto [it, inserted] = caller.basicBlocks.emplace(
      exitName, std::make_unique<BasicBlock>(exitName));
  auto *exitBlock = it->second.get();
  for (const auto &[_, block] : exitIncoming)
    block->terminator = std::make_unique<BrInst>(exitBlock);

  Operand::SSA phiResult{exitName + ".phi"};
  exitBlock->phis.emplace_back(std::make_unique<PhiInst>(
      phiResult, std::make_unique<TypeModule>(*callee.returnType),
      std::move(exitIncoming)));
  return {exitBlock, phiResult};
}

bool FunctionInliner::inlineCalls(FunctionModule *caller) {
  const auto &node = callGraph.nodes.at(caller);
  const bool recursiveCaller =
      node.callees.contains(caller) ||
      callGraph.components.at(node.componentId).size() > 1;

  // Leaving a call in a small wrapper can prevent its own inlining.
  const bool smallWrapper = isInlineSupportedType(*caller->returnType) &&
                            caller->basicBlocks.size() <= maxInlineBlocks;

  // Callees outside the current SCC have already been processed. Cache their
  // costs for this caller, but decide separately for each call site.
  std::unordered_map<FunctionModule *, InlineCost> costs;
  bool needsImmediateCheck = false;
  for (auto *callee : node.callees) {
    if (callGraph.sameSCC(caller, callee) || !canInline(*callee))
      continue;
    auto cost = estimateCost(*callee);
    // Aggregate temporaries that survive SROA cost stack space at every depth.
    if (recursiveCaller && cost.hasAggregateOps)
      continue;
    needsImmediateCheck |= !smallWrapper && cost.lowBenefitLoop;
    costs.emplace(callee, cost);
  }
  if (costs.empty())
    return false;

  std::vector<BasicBlock *> originalBlocks;
  originalBlocks.reserve(caller->basicBlocks.size());
  if (needsImmediateCheck) {
    // From entry, a dominating call is always reached before its uses.
    std::unordered_set<BasicBlock *> seen{caller->entry};
    originalBlocks.push_back(caller->entry);
    for (std::size_t i = 0; i < originalBlocks.size(); ++i) {
      for (auto *successor : originalBlocks[i]->successors) {
        if (seen.insert(successor).second)
          originalBlocks.push_back(successor);
      }
    }
  } else {
    for (auto &[_, block] : caller->basicBlocks)
      originalBlocks.push_back(block.get());
  }

  bool cfgChanged = false;
  std::unordered_map<std::string, Operand> replacements;
  SSAReplacer replacer(replacements);
  for (auto &block : originalBlocks) {
    auto originalInsts = std::exchange(block->insts, {});
    auto originalTerminator = std::move(block->terminator);
    BasicBlock *currentBlock = block;
    currentBlock->insts.reserve(originalInsts.size());
    for (auto &inst : originalInsts) {
      if (auto *call = dynamic_cast<CallInst *>(inst.get())) {
        // Earlier inlined calls may have exposed immediate arguments.
        if (needsImmediateCheck && !replacements.empty())
          call->accept(&replacer);
        auto *target = callGraph.getFunctionByName(call->calleeName);
        auto it = costs.find(target);
        if (it != costs.end() &&
            shouldInline(it->second, *call, smallWrapper)) {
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
    if (currentBlock == block)
      continue;

    // The original outgoing edges now leave the last inlined exit block.
    cfgChanged = true;
    for (auto *successor : block->successors) {
      for (auto &phi : successor->phis) {
        for (auto &[value, predecessor] : phi->incoming) {
          if (predecessor == block)
            predecessor = currentBlock;
        }
      }
    }
  }
  if (replacements.empty())
    return false;
  caller->accept(&replacer);
  if (cfgChanged) {
    CFGBuilder rebuild(*caller);
  }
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

#pragma once
#include "CallGraphBuilder.hpp"
#include "IRBaseVisitor.hpp"
#include "IRGenerator.hpp"
#include <any>
#include <cstddef>
#include <memory>
#include <string>
#include <unordered_map>

class FunctionInliner {
public:
  explicit FunctionInliner(IRModules &modules);
  bool run();

private:
  IRModules &modules;
  struct InlineContext : public IRBaseVisitor {
    std::unordered_map<BasicBlock *, BasicBlock *> blockMap;
    std::unordered_map<std::string, Operand> valueMap;
    std::unique_ptr<Instruction> cloned;
    std::unique_ptr<Terminator> clonedTerminator;
    std::unique_ptr<PhiInst> clonedPhi;
    std::size_t inlineId;
    std::size_t ssaCounter = 0;

    InlineContext(const FunctionModule &callee, const CallInst &call,
                  std::size_t inlineId);
    Operand replace(const Operand &operand) const;
    Operand::SSA replaceSSA(const Operand::SSA &ssa) const;
    BasicBlock *replaceBlock(BasicBlock *oldBlock) const {
      if (blockMap.contains(oldBlock)) {
        return blockMap.at(oldBlock);
      }
      return oldBlock;
    }
    void defineSSA(const Operand::SSA &oldSSA);
    void defineBlock(BasicBlock &oldBlock, FunctionModule &caller);

    struct prepareScanner : public IRBaseVisitor {
      InlineContext *owner;
      FunctionModule *caller;
      prepareScanner(InlineContext *ctx, FunctionModule *caller);
      std::any visitBasicBlock(BasicBlock *) override;
      std::any visitBinaryInst(BinaryInst *) override;
      std::any visitICmpInst(ICmpInst *) override;
      std::any visitCastInst(CastInst *) override;
      std::any visitLoadInst(LoadInst *) override;
      std::any visitGEPInst(GEPInst *) override;
      std::any visitPhiInst(PhiInst *) override;
      std::any visitInsertValueInst(InsertValueInst *) override;
      std::any visitExtractValueInst(ExtractValueInst *) override;
    };

    void prepare(FunctionModule &caller, FunctionModule &callee,
                 BasicBlock *currentBlock);
    std::any visitBinaryInst(BinaryInst *) override;
    std::any visitICmpInst(ICmpInst *) override;
    std::any visitCastInst(CastInst *) override;
    std::any visitLoadInst(LoadInst *) override;
    std::any visitStoreInst(StoreInst *) override;
    std::any visitGEPInst(GEPInst *) override;
    std::any visitBrInst(BrInst *) override;
    std::any visitCondBrInst(CondBrInst *) override;
    std::any visitInsertValueInst(InsertValueInst *) override;
    std::any visitExtractValueInst(ExtractValueInst *) override;
    std::any visitPhiInst(PhiInst *) override;
    std::unique_ptr<Instruction> cloneInst(Instruction &inst);
    std::unique_ptr<Terminator> cloneTerminator(Terminator &terminator);
    std::unique_ptr<PhiInst> clonePhi(PhiInst &inst);
  };
  struct InlineResult {
    BasicBlock *exitBlock;
    Operand returnValue;
  };

  inline static std::size_t blockCounter = 0;
  inline static std::size_t inlineCounter = 0;
  inline static constexpr std::size_t maxInlineBlocks = 8;
  inline static constexpr std::size_t maxInlineInsts = 22;
  CallGraph callGraph;

  static bool isSimpleLoop(const FunctionModule &fn);
  static bool hasSimpleParameterUses(const FunctionModule &fn);
  bool isInlineSupportedType(const TypeModule &type) const;
  bool isInlineSupportedInst(const Instruction &inst) const;
  bool canInline(const FunctionModule &callee) const;
  struct InlineCost {
    std::size_t instructions = 0;
    bool lowBenefitLoop = false;
    bool hasAggregateOps = false;
  };
  static InlineCost estimateCost(const FunctionModule &callee);
  bool shouldInline(const InlineCost &cost, const CallInst &call,
                    bool smallWrapper) const;

  InlineResult inlineCall(FunctionModule &caller, FunctionModule &callee,
                          const CallInst &call, BasicBlock *currentBlock);
  bool inlineCalls(FunctionModule *caller);
};

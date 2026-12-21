#pragma once

#include "AsmProgram.hpp"
#include "IRBaseVisitor.hpp"
#include "IRGenerator.hpp"
#include <any>
#include <array>
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

struct LiveRange {
  int startPoint;
  int endPoint;
};

struct LiveInterval {
  // After the backward scan, ranges are disjoint and ordered by start.
  std::vector<LiveRange> liveRanges;
  std::vector<int> usePositions;
  std::optional<Register> regId;
  std::array<std::size_t, 32> saveCost{};

  int startPoint() const;
  int endPoint() const;
  void addRange(int start, int end);
  int nextUseAtOrAfter(int position) const;
};

struct BlockLiveInfo {
  int startPoint;
  int endPoint;

  std::unordered_set<std::string> use;
  std::unordered_set<std::string> def;
  std::unordered_set<std::string> liveIn;
  std::unordered_set<std::string> liveOut;
};

struct InstLiveInfo {
  int position;
  std::vector<std::string> uses;
  std::optional<std::string> def;
  void addUse(const Operand &operand);
};

class LiveAnalyzer : public IRBaseVisitor {

  std::vector<BasicBlock *> reversePostOrder;

  std::unordered_map<BasicBlock *, BlockLiveInfo> blockInfo;

  std::unordered_map<Instruction *, InstLiveInfo> instInfo;

  std::unordered_map<std::string, LiveInterval> intervals;

  std::unordered_set<std::string> stackOnly;

  std::map<std::pair<BasicBlock *, BasicBlock *>,
           std::unordered_set<std::string>>
      phiUses;

  std::unordered_map<CallInst *, std::vector<std::string>> liveAcrossCalls;

  void markStackOnlyIfAggregate(const Operand::SSA &ssa,
                                const TypeModule &type);

public:
  // The allocator records register assignments in the returned intervals.
  std::unordered_map<std::string, LiveInterval> &getIntervals() &;
  const std::unordered_map<std::string, LiveInterval> &getIntervals() const &;
  const std::unordered_map<std::string, LiveInterval> &
  getIntervals() const && = delete;
  const std::unordered_set<std::string> &getStackOnly() const;
  // Include every call, even when its list of live SSA values is empty.
  const std::unordered_map<CallInst *, std::vector<std::string>> &
  getLiveAcrossCalls() const;

  LiveAnalyzer(FunctionModule &function);
  std::any visitAllocaInst(AllocaInst *) override;
  std::any visitLoadInst(LoadInst *) override;
  std::any visitStoreInst(StoreInst *) override;
  std::any visitBinaryInst(BinaryInst *) override;
  std::any visitICmpInst(ICmpInst *) override;
  std::any visitCastInst(CastInst *) override;
  std::any visitCallInst(CallInst *) override;
  std::any visitGEPInst(GEPInst *) override;
  std::any visitInsertValueInst(InsertValueInst *) override;
  std::any visitExtractValueInst(ExtractValueInst *) override;
  std::any visitBrInst(BrInst *) override;
  std::any visitCondBrInst(CondBrInst *) override;
  std::any visitReturnInst(ReturnInst *) override;
};

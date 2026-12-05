#include "IRBaseVisitor.hpp"
#include "IRGenerator.hpp"
#include <cstddef>
#include <optional>
#include <unordered_map>
#include <utility>

enum class stackTag {
  Addr,
  Value,
};

class FrameManager : public IRBaseVisitor {
private:
  IRModules *modules;

public:
  std::unordered_map<std::string, std::pair<stackTag, std::size_t>>
      stackOffsetMap;
  std::unordered_map<BasicBlock *, ICmpInst *> branchComparisonTable;
  std::size_t currentOffset = 0;
  std::size_t frameSize = 0;
  std::optional<std::size_t> phiStartOffset = std::nullopt;
  FunctionModule *currentFunction = nullptr;

public:
  FrameManager(IRModules &modules) : modules(&modules) {}
  void clear() {
    stackOffsetMap.clear();
    branchComparisonTable.clear();
    currentOffset = frameSize = 0;
  }
  TypeLayout distributeLayout(const TypeModule &type) const;
  void alignUp(std::size_t alignment);
  std::any visitFunctionModule(FunctionModule *node) override;
  std::any visitBasicBlock(BasicBlock *node) override;
  std::any visitPhiInst(PhiInst *node) override;
  std::any visitAllocaInst(AllocaInst *node) override;
  std::any visitLoadInst(LoadInst *node) override;
  std::any visitBinaryInst(BinaryInst *node) override;
  std::any visitICmpInst(ICmpInst *node) override;
  std::any visitCastInst(CastInst *node) override;
  std::any visitCallInst(CallInst *node) override;
  std::any visitGEPInst(GEPInst *node) override;
  std::any visitInsertvalueInst(InsertvalueInst *node) override;
  std::any visitExtractvalueInst(ExtractvalueInst *node) override;
};

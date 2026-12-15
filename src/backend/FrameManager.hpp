#include "Assemble.hpp"
#include "IRBaseVisitor.hpp"
#include "IRGenerator.hpp"
#include "RegisterManager.hpp"
#include <cstddef>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>

enum class stackTag {
  StackAddr,
  StoredValue,
};

class FrameManager : public IRBaseVisitor {
private:
  IRModules *modules;
  const RegisterManager &registerManager;

public:
  std::unordered_map<std::string, std::pair<stackTag, std::size_t>>
      stackOffsetMap;
  std::unordered_map<std::string, Register> registerMap;
  std::unordered_map<BasicBlock *, ICmpInst *> branchComparisonTable;
  std::size_t currentOffset = 0;
  std::size_t frameSize = 0;
  std::optional<std::size_t> phiStartOffset = std::nullopt;
  std::size_t callSaveOffset = 0;
  FunctionModule *currentFunction = nullptr;

public:
  FrameManager(const RegisterManager &registerManager)
      : modules(registerManager.modules), registerManager(registerManager) {}
  void clear() {
    stackOffsetMap.clear();
    registerMap.clear();
    branchComparisonTable.clear();
    currentOffset = frameSize = 0;
  }
  const RegisterSet &getSaveSet(CallInst *call) const {
    return registerManager.allocateResult.at(currentFunction).saveSet.at(call);
  }
  TypeLayout distributeLayout(const TypeModule &type) const;
  void alignUp(std::size_t alignment);
  std::any visitFunctionModule(FunctionModule *) override;
  std::any visitBasicBlock(BasicBlock *) override;
  std::any visitPhiInst(PhiInst *) override;
  std::any visitAllocaInst(AllocaInst *) override;
  std::any visitLoadInst(LoadInst *) override;
  std::any visitBinaryInst(BinaryInst *) override;
  std::any visitICmpInst(ICmpInst *) override;
  std::any visitCastInst(CastInst *) override;
  std::any visitCallInst(CallInst *) override;
  std::any visitGEPInst(GEPInst *) override;
  std::any visitInsertvalueInst(InsertvalueInst *) override;
  std::any visitExtractvalueInst(ExtractvalueInst *) override;
};

#pragma once
#include "AsmBaseVisitor.hpp"
#include "AsmProgram.hpp"
#include "RegisterManager.hpp"
#include <any>
#include <array>
#include <memory>
#include <vector>

struct InstInfo {
  RegisterSet uses;
  RegisterSet defs;
  // Rewritable sources, valid only while the instruction is alive.
  std::array<Register *, 2> operands{};
  bool isBarrier = false;
  bool isBranch = false;
};

class InstructionEliminator : public AsmBaseVisitor {
private:
  InstInfo getInstInfo(RV32IM_Inst *inst);
  RegisterSet findDeadOnEdge(const RV32IM_Function &function);

  // Entry i contains registers known to be dead after instruction i.
  std::vector<RegisterSet>
  analyzeDeadRegs(const std::vector<std::unique_ptr<RV32IM_Inst>> &insts,
                  RegisterSet deadOnEdge);

  bool eliminate(std::vector<std::unique_ptr<RV32IM_Inst>> &insts,
                 RegisterSet deadOnEdge = {});

  bool
  calculateWithRegEliminate(std::vector<std::unique_ptr<RV32IM_Inst>> &insts,
                            const std::vector<RegisterSet> &deadAfter);
  bool
  calculateWithImmEliminate(std::vector<std::unique_ptr<RV32IM_Inst>> &insts,
                            const std::vector<RegisterSet> &deadAfter);

  bool loadEliminate(std::vector<std::unique_ptr<RV32IM_Inst>> &insts,
                     const std::vector<RegisterSet> &deadAfter);
  bool loadImmEliminate(std::vector<std::unique_ptr<RV32IM_Inst>> &insts,
                        const std::vector<RegisterSet> &deadAfter);

  bool mulImmEliminate(std::vector<std::unique_ptr<RV32IM_Inst>> &insts,
                       const std::vector<RegisterSet> &deadAfter);
  bool forwardOperands(std::vector<std::unique_ptr<RV32IM_Inst>> &insts,
                       const std::vector<RegisterSet> &deadAfter);

  bool selfCopyEliminate(std::vector<std::unique_ptr<RV32IM_Inst>> &insts);
  bool fallThroughEliminate(RV32IM_Function &function);

public:
  std::any visitRV32_IMFunction(RV32IM_Function *function) override;
  std::any visitRV32_IMBasicBlock(RV32IM_BasicBlock *block) override;
};

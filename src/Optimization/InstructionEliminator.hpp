#pragma once
#include "Assemble.hpp"
#include "AssembleBaseVisitor.hpp"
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

class InstructionEliminator : public AssembleBaseVisitor {
private:
  using InstList = std::vector<std::unique_ptr<RV32IM_Inst>>;

  InstInfo getInstInfo(RV32IM_Inst *inst);
  RegisterSet findDeadOnEdge(const RV32IM_Function &function);

  // Entry i contains registers known to be dead after instruction i.
  std::vector<RegisterSet> analyzeDeadRegs(const InstList &insts,
                                           RegisterSet deadOnEdge);

  bool eliminate(InstList &insts, RegisterSet deadOnEdge = {});

  bool calculateWithRegEliminate(InstList &insts,
                                 const std::vector<RegisterSet> &deadAfter);
  bool calculateWithImmEliminate(InstList &insts,
                                 const std::vector<RegisterSet> &deadAfter);

  bool loadEliminate(InstList &insts,
                     const std::vector<RegisterSet> &deadAfter);
  bool loadImmEliminate(InstList &insts,
                        const std::vector<RegisterSet> &deadAfter);

  bool mulImmEliminate(InstList &insts,
                       const std::vector<RegisterSet> &deadAfter);
  bool forwardOperands(InstList &insts,
                       const std::vector<RegisterSet> &deadAfter);

  bool selfCopyEliminate(InstList &insts);
  bool fallThroughEliminate(RV32IM_Function &function);

public:
  std::any visitRV32_IMFunction(RV32IM_Function *function) override;
  std::any visitRV32_IMBasicBlock(RV32IM_BasicBlock *block) override;
};

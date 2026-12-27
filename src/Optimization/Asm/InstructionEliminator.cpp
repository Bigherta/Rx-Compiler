#include "InstructionEliminator.hpp"
#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <ranges>
#include <unordered_map>
#include <utility>

namespace {

bool simplifyIdentities(std::vector<std::unique_ptr<RV32IM_Inst>> &insts) {
  bool changed = false;
  for (auto &inst : insts) {
    auto *op = inst.get();
    if (auto *alu = dynamic_cast<RV32IM_I_Calculate_Inst *>(op)) {
      const bool zeroIdentity =
          alu->imm == 0 && (dynamic_cast<RV32IM_AddiInst *>(op) ||
                            dynamic_cast<RV32IM_OriInst *>(op) ||
                            dynamic_cast<RV32IM_XoriInst *>(op) ||
                            dynamic_cast<RV32IM_SlliInst *>(op) ||
                            dynamic_cast<RV32IM_SrliInst *>(op) ||
                            dynamic_cast<RV32IM_SraiInst *>(op));
      const bool allOnes = alu->imm == -1 && dynamic_cast<RV32IM_AndiInst *>(op);
      if (alu->rd == Register::zero || !(zeroIdentity || allOnes))
        continue;
      inst = std::make_unique<RV32IM_MvInst>(alu->rd, alu->rs1);
    } else if (auto *reg = dynamic_cast<RV32IM_R_Inst *>(op);
               reg && reg->rd != Register::zero) {
      const bool shiftByZero =
          reg->rs2 == Register::zero && (dynamic_cast<RV32IM_SllInst *>(reg) ||
                                         dynamic_cast<RV32IM_SrlInst *>(reg) ||
                                         dynamic_cast<RV32IM_SraInst *>(reg));
      const bool zeroIdentity =
          (reg->rs1 == Register::zero || reg->rs2 == Register::zero) &&
          (dynamic_cast<RV32IM_AddInst *>(reg) ||
           dynamic_cast<RV32IM_OrInst *>(reg) ||
           dynamic_cast<RV32IM_XorInst *>(reg));
      if (!shiftByZero && !zeroIdentity)
        continue;
      auto source = reg->rs2 == Register::zero ? reg->rs1 : reg->rs2;
      inst = std::make_unique<RV32IM_MvInst>(reg->rd, source);
    } else {
      continue;
    }
    changed = true;
  }
  return changed;
}

bool foldResultCopies(std::vector<std::unique_ptr<RV32IM_Inst>> &insts,
                      const std::vector<RegisterSet> &deadAfter) {
  bool changed = false;
  for (std::size_t i = 0; i + 1 < insts.size(); ++i) {
    auto *mv = dynamic_cast<RV32IM_MvInst *>(insts[i + 1].get());
    if (!mv || mv->rd == Register::zero || mv->rs == Register::zero ||
        mv->rd == mv->rs || !deadAfter[i + 1].contains(mv->rs))
      continue;
    auto *op = insts[i].get();
    if (auto *r = dynamic_cast<RV32IM_R_Inst *>(op); r && r->rd == mv->rs)
      r->rd = mv->rd;
    else if (auto *imm = dynamic_cast<RV32IM_I_Calculate_Inst *>(op);
             imm && imm->rd == mv->rs)
      imm->rd = mv->rd;
    else
      continue;
    insts[i + 1].reset();
    changed = true;
  }
  return changed;
}

} // namespace

InstInfo InstructionEliminator::getInstInfo(RV32IM_Inst *inst) {
  InstInfo info;
  if (auto *jump = dynamic_cast<RV32IM_JalrInst *>(inst)) {
    info.uses.insert(jump->rs1);
    info.isBarrier = true;
  } else if (auto *binary = dynamic_cast<RV32IM_R_Inst *>(inst)) {
    info.operands = {&binary->rs1, &binary->rs2};
    info.defs.insert(binary->rd);
  } else if (auto *immediate = dynamic_cast<RV32IM_I_Inst *>(inst)) {
    info.operands = {&immediate->rs1};
    info.defs.insert(immediate->rd);
  } else if (auto *store = dynamic_cast<RV32IM_S_Inst *>(inst)) {
    info.operands = {&store->rs1, &store->rs2};
  } else if (auto *copy = dynamic_cast<RV32IM_MvInst *>(inst)) {
    info.operands = {&copy->rs};
    info.defs.insert(copy->rd);
  } else if (auto *constant = dynamic_cast<RV32IM_LiInst *>(inst)) {
    info.defs.insert(constant->rd);
  } else if (auto *branch = dynamic_cast<RV32IM_B_Inst *>(inst)) {
    info.operands = {&branch->rs1, &branch->rs2};
    info.isBranch = true;
  } else if (auto *zeroBranch = dynamic_cast<RV32IM_BZ_Inst *>(inst)) {
    info.operands = {&zeroBranch->rs};
    info.isBranch = true;
  } else if (auto *negate = dynamic_cast<RV32IM_NegInst *>(inst)) {
    info.uses.insert(negate->rs);
    info.defs.insert(negate->rd);
  } else if (auto *complement = dynamic_cast<RV32IM_NotInst *>(inst)) {
    info.uses.insert(complement->rs);
    info.defs.insert(complement->rd);
  } else {
    info.isBarrier = true;
  }
  for (auto *operand : info.operands)
    if (operand)
      info.uses.insert(*operand);
  return info;
}

RegisterSet
InstructionEliminator::findDeadOnEdge(const RV32IM_Function &function) {
  // CodeGenerator reserves these temporaries. Exclude any that a block
  // explicitly reads before its first write, including in phi transfer blocks.
  RegisterSet scratch(std::vector{Register::t0, Register::t1, Register::t2});
  for (const auto &block : function.blocks) {
    RegisterSet written;
    for (const auto &inst : block->insts) {
      if ((scratch - written).empty())
        break;
      auto info = getInstInfo(inst.get());
      scratch = scratch - (info.uses - written);
      written |= info.defs;
    }
  }
  return scratch;
}

std::vector<RegisterSet> InstructionEliminator::analyzeDeadRegs(
    const std::vector<std::unique_ptr<RV32IM_Inst>> &insts,
    RegisterSet deadOnEdge) {
  std::vector<RegisterSet> deadAfter(insts.size());
  RegisterSet dead = deadOnEdge;
  for (std::size_t i = insts.size(); i-- > 0;) {
    auto *inst = insts[i].get();
    auto info = getInstInfo(inst);
    if (info.isBranch)
      dead &= deadOnEdge; // Dead on both the taken and fall-through paths.
    else if (info.isBarrier) {
      if (dynamic_cast<RV32IM_JInst *>(inst))
        dead = deadOnEdge;
      else if (dynamic_cast<RV32IM_CallInst *>(inst) ||
               dynamic_cast<RV32IM_RetInst *>(inst)) {
        // Only t0 among the reserved temporaries can carry a return value.
        dead &= deadOnEdge;
        dead.erase(Register::t0);
      } else
        dead = {};
    }
    deadAfter[i] = dead;
    dead = (dead | info.defs) - info.uses;
  }
  return deadAfter;
}

bool InstructionEliminator::eliminate(
    std::vector<std::unique_ptr<RV32IM_Inst>> &insts, RegisterSet deadOnEdge) {
  bool changed = false;
  // In the emitted bnez/beqz pair, reaching the second test proves it true.
  if (insts.size() >= 2) {
    auto *branchNonzero =
        dynamic_cast<RV32IM_BnezInst *>(insts[insts.size() - 2].get());
    auto *branchZero = dynamic_cast<RV32IM_BeqzInst *>(insts.back().get());
    if (branchNonzero && branchZero && branchNonzero->rs == branchZero->rs) {
      insts.back() = std::make_unique<RV32IM_JInst>(branchZero->label);
      changed = true;
    }
  }
  changed |= simplifyIdentities(insts);
  auto deadAfter = analyzeDeadRegs(insts, deadOnEdge);
  changed |= calculateWithRegEliminate(insts, deadAfter);
  changed |= calculateWithImmEliminate(insts, deadAfter);
  changed |= loadEliminate(insts, deadAfter);
  changed |= loadImmEliminate(insts, deadAfter);
  changed |= mulImmEliminate(insts, deadAfter);
  changed |= forwardOperands(insts, deadAfter);
  changed |= selfCopyEliminate(insts);
  // Recompute liveness before retargeting if any earlier rewrite fired.
  if (!changed)
    changed = foldResultCopies(insts, deadAfter);
  // Keep indices aligned with deadAfter until the end of this round.
  if (changed)
    std::erase_if(insts, [](const auto &inst) { return !inst; });
  return changed;
}

bool InstructionEliminator::calculateWithRegEliminate(
    std::vector<std::unique_ptr<RV32IM_Inst>> &insts,
    const std::vector<RegisterSet> &deadAfter) {
  bool changed = false;
  for (std::size_t i = 0; i + 3 < insts.size(); ++i) {
    auto *firstCopy = dynamic_cast<RV32IM_MvInst *>(insts[i].get());
    auto *secondCopy = dynamic_cast<RV32IM_MvInst *>(insts[i + 1].get());
    auto *binary = dynamic_cast<RV32IM_R_Inst *>(insts[i + 2].get());
    auto *resultCopy = dynamic_cast<RV32IM_MvInst *>(insts[i + 3].get());
    if (!firstCopy || !secondCopy || !binary || !resultCopy)
      continue;
    if (resultCopy->rs != binary->rd)
      continue;
    if (firstCopy->rd == Register::zero || secondCopy->rd == Register::zero ||
        binary->rd == Register::zero)
      continue;
    RegisterSet removed(std::vector{firstCopy->rd, secondCopy->rd, binary->rd});
    removed.erase(resultCopy->rd);
    if (!(removed - deadAfter[i + 3]).empty())
      continue;
    auto resolve = [&](Register reg) {
      if (reg == secondCopy->rd)
        reg = secondCopy->rs;
      if (reg == firstCopy->rd)
        reg = firstCopy->rs;
      return reg;
    };
    binary->rs1 = resolve(binary->rs1);
    binary->rs2 = resolve(binary->rs2);
    binary->rd = resultCopy->rd;
    insts[i].reset();
    insts[i + 1].reset();
    insts[i + 3].reset();
    changed = true;
  }
  return changed;
}

bool InstructionEliminator::calculateWithImmEliminate(
    std::vector<std::unique_ptr<RV32IM_Inst>> &insts,
    const std::vector<RegisterSet> &deadAfter) {
  bool changed = false;
  for (std::size_t i = 0; i + 2 < insts.size(); ++i) {
    auto *inputCopy = dynamic_cast<RV32IM_MvInst *>(insts[i].get());
    auto *calculation =
        dynamic_cast<RV32IM_I_Calculate_Inst *>(insts[i + 1].get());
    auto *resultCopy = dynamic_cast<RV32IM_MvInst *>(insts[i + 2].get());
    if (!inputCopy || !calculation || !resultCopy)
      continue;
    if (resultCopy->rs != calculation->rd)
      continue;
    if (inputCopy->rd == Register::zero || resultCopy->rd == Register::zero ||
        calculation->rd == Register::zero)
      continue;
    RegisterSet removed(std::vector{inputCopy->rd, calculation->rd});
    removed.erase(resultCopy->rd);
    if (!(removed - deadAfter[i + 2]).empty())
      continue;
    if (calculation->rs1 == inputCopy->rd)
      calculation->rs1 = inputCopy->rs;
    calculation->rd = resultCopy->rd;
    insts[i].reset();
    insts[i + 2].reset();
    changed = true;
  }
  return changed;
}

bool InstructionEliminator::loadEliminate(
    std::vector<std::unique_ptr<RV32IM_Inst>> &insts,
    const std::vector<RegisterSet> &deadAfter) {
  bool changed = false;
  for (std::size_t i = 0; i + 1 < insts.size(); ++i) {
    auto *load = dynamic_cast<RV32IM_LwInst *>(insts[i].get());
    auto *resultCopy = dynamic_cast<RV32IM_MvInst *>(insts[i + 1].get());
    if (!load || !resultCopy || resultCopy->rs != load->rd)
      continue;
    if (resultCopy->rd == Register::zero || load->rd == Register::zero)
      continue;
    if (load->rd != resultCopy->rd && !deadAfter[i + 1].contains(load->rd))
      continue;
    load->rd = resultCopy->rd;
    insts[i + 1].reset();
    changed = true;
  }
  return changed;
}

bool InstructionEliminator::loadImmEliminate(
    std::vector<std::unique_ptr<RV32IM_Inst>> &insts,
    const std::vector<RegisterSet> &deadAfter) {
  bool changed = false;
  for (std::size_t i = 0; i + 1 < insts.size(); ++i) {
    auto *constant = dynamic_cast<RV32IM_LiInst *>(insts[i].get());
    auto *resultCopy = dynamic_cast<RV32IM_MvInst *>(insts[i + 1].get());
    if (!constant || !resultCopy || resultCopy->rs != constant->rd)
      continue;
    if (resultCopy->rd == Register::zero || constant->rd == Register::zero)
      continue;
    if (constant->rd != resultCopy->rd &&
        !deadAfter[i + 1].contains(constant->rd))
      continue;
    constant->rd = resultCopy->rd;
    insts[i + 1].reset();
    changed = true;
  }
  return changed;
}

bool InstructionEliminator::mulImmEliminate(
    std::vector<std::unique_ptr<RV32IM_Inst>> &insts,
    const std::vector<RegisterSet> &deadAfter) {
  bool changed = false;
  for (std::size_t i = 1; i < insts.size(); ++i) {
    auto *multiply = dynamic_cast<RV32IM_MulInst *>(insts[i].get());
    auto *factor = dynamic_cast<RV32IM_LiInst *>(insts[i - 1].get());
    if (!multiply || !factor || factor->rd == Register::zero)
      continue;
    const bool factorOnLeft = multiply->rs1 == factor->rd;
    const bool factorOnRight = multiply->rs2 == factor->rd;
    if (factorOnLeft == factorOnRight)
      continue;
    Register input = factorOnLeft ? multiply->rs2 : multiply->rs1;
    Register result = multiply->rd;
    if (factor->rd != result && !deadAfter[i].contains(factor->rd))
      continue;
    const auto multiplier = static_cast<std::uint32_t>(factor->imm);
    auto *inputDef = i >= 2 ? insts[i - 2].get() : nullptr;
    const bool canDropInput = input != Register::zero &&
                              (input == result || deadAfter[i].contains(input));
    std::unique_ptr<RV32IM_Inst> shift;
    if (auto *indexLoad = dynamic_cast<RV32IM_LiInst *>(inputDef);
        indexLoad && indexLoad->rd == input && canDropInput) {
      // Constant GEP index and stride: compute the low RV32 word directly.
      auto product = static_cast<std::uint32_t>(indexLoad->imm) * multiplier;
      insts[i] = std::make_unique<RV32IM_LiInst>(
          result, static_cast<std::int32_t>(product));
      insts[i - 2].reset();
    } else if (multiplier == 0) {
      insts[i] = std::make_unique<RV32IM_LiInst>(result, 0);
    } else if (multiplier == 1) {
      insts[i] = std::make_unique<RV32IM_MvInst>(result, input);
    } else if (std::has_single_bit(multiplier)) {
      insts[i] = std::make_unique<RV32IM_SlliInst>(
          input, std::countr_zero(multiplier), result);
    } else {
      const bool add = std::has_single_bit(multiplier - 1u);
      const auto power = add ? multiplier - 1u : multiplier + 1u;
      if (!std::has_single_bit(power))
        continue;

      // Reuse the factor register so both instructions can read the original x.
      const Register shifted = factor->rd;
      if (auto *copy = dynamic_cast<RV32IM_MvInst *>(inputDef);
          copy && copy->rd == input && copy->rs != shifted && canDropInput) {
        input = copy->rs;
        insts[i - 2].reset();
      }
      shift = std::make_unique<RV32IM_SlliInst>(input, std::countr_zero(power),
                                                shifted);
      if (add)
        insts[i] = std::make_unique<RV32IM_AddInst>(shifted, input, result);
      else
        insts[i] = std::make_unique<RV32IM_SubInst>(shifted, input, result);
    }
    insts[i - 1] = std::move(shift);
    changed = true;
  }
  return changed;
}

bool InstructionEliminator::forwardOperands(
    std::vector<std::unique_ptr<RV32IM_Inst>> &insts,
    const std::vector<RegisterSet> &deadAfter) {
  bool changed = false;
  for (std::size_t i = 0; i + 1 < insts.size(); ++i) {
    Register temporary;
    Register source = Register::zero;
    int imm = 0;
    if (auto *copy = dynamic_cast<RV32IM_MvInst *>(insts[i].get())) {
      temporary = copy->rd;
      source = copy->rs;
    } else if (auto *constant = dynamic_cast<RV32IM_LiInst *>(insts[i].get())) {
      temporary = constant->rd;
      imm = constant->imm;
    } else {
      continue;
    }
    if (temporary == Register::zero || imm < -2048 || imm > 2047)
      continue;

    // Allow one independent instruction to load the other operand.
    for (std::size_t use = i + 1; use < insts.size() && use <= i + 2; ++use) {
      auto &consumer = insts[use];
      auto info = getInstInfo(consumer.get());
      if (info.isBarrier)
        break;
      if (!info.uses.contains(temporary)) {
        if (info.isBranch || info.defs.contains(temporary) ||
            info.defs.contains(source))
          break;
        continue;
      }
      if (!info.operands[0] ||
          !(info.defs | deadAfter[use]).contains(temporary))
        break;

      if (imm == 0) {
        for (auto *operand : info.operands)
          if (operand && *operand == temporary)
            *operand = source;
      } else {
        auto *op = dynamic_cast<RV32IM_R_Inst *>(consumer.get());
        if (!op || op->rs1 == op->rs2)
          break;
        Register base = op->rs1 == temporary ? op->rs2 : op->rs1;
        if (dynamic_cast<RV32IM_AddInst *>(op))
          consumer = std::make_unique<RV32IM_AddiInst>(base, imm, op->rd);
        else if (dynamic_cast<RV32IM_AndInst *>(op))
          consumer = std::make_unique<RV32IM_AndiInst>(base, imm, op->rd);
        else if (dynamic_cast<RV32IM_OrInst *>(op))
          consumer = std::make_unique<RV32IM_OriInst>(base, imm, op->rd);
        else if (dynamic_cast<RV32IM_XorInst *>(op))
          consumer = std::make_unique<RV32IM_XoriInst>(base, imm, op->rd);
        else
          break;
      }
      insts[i].reset();
      changed = true;
      break;
    }
  }
  return changed;
}

bool InstructionEliminator::selfCopyEliminate(
    std::vector<std::unique_ptr<RV32IM_Inst>> &insts) {
  bool changed = false;
  for (auto &inst : insts)
    if (auto *copy = dynamic_cast<RV32IM_MvInst *>(inst.get());
        copy && copy->rd == copy->rs) {
      inst.reset();
      changed = true;
    }
  return changed;
}

bool InstructionEliminator::fallThroughEliminate(RV32IM_Function &function) {
  auto &blocks = function.blocks;
  bool changed = false;
  for (std::size_t i = 0; i + 1 < blocks.size(); ++i) {
    auto &insts = blocks[i]->insts;
    if (insts.empty())
      continue;
    const auto *jump = dynamic_cast<RV32IM_JInst *>(insts.back().get());
    if (!jump)
      continue;

    const auto &next = blocks[i + 1]->blockName;
    const auto &target = jump->symbol;
    if (target == next) {
      insts.pop_back();
      changed = true;
      continue;
    }

    constexpr std::size_t maxSkippedInsts = (4094 - 4) / 8;
    if (insts.size() < 2 || i + 2 >= blocks.size() ||
        target != blocks[i + 2]->blockName ||
        blocks[i + 1]->insts.size() > maxSkippedInsts)
      continue;

    auto &condition = insts[insts.size() - 2];
    std::unique_ptr<RV32IM_Inst> inverted;
    if (auto *branch = dynamic_cast<RV32IM_B_Inst *>(condition.get());
        branch && branch->label == next) {
      const Register lhs = branch->rs1, rhs = branch->rs2;
      if (dynamic_cast<RV32IM_BeqInst *>(branch))
        inverted = std::make_unique<RV32IM_BneInst>(lhs, rhs, target);
      else if (dynamic_cast<RV32IM_BneInst *>(branch))
        inverted = std::make_unique<RV32IM_BeqInst>(lhs, rhs, target);
      else if (dynamic_cast<RV32IM_BltInst *>(branch))
        inverted = std::make_unique<RV32IM_BgeInst>(lhs, rhs, target);
      else if (dynamic_cast<RV32IM_BgeInst *>(branch))
        inverted = std::make_unique<RV32IM_BltInst>(lhs, rhs, target);
      else if (dynamic_cast<RV32IM_BltuInst *>(branch))
        inverted = std::make_unique<RV32IM_BgeuInst>(lhs, rhs, target);
      else if (dynamic_cast<RV32IM_BgeuInst *>(branch))
        inverted = std::make_unique<RV32IM_BltuInst>(lhs, rhs, target);
    } else if (auto *bz = dynamic_cast<RV32IM_BZ_Inst *>(condition.get());
               bz && bz->label == next) {
      if (dynamic_cast<RV32IM_BeqzInst *>(bz))
        inverted = std::make_unique<RV32IM_BnezInst>(bz->rs, target);
      else if (dynamic_cast<RV32IM_BnezInst *>(bz))
        inverted = std::make_unique<RV32IM_BeqzInst>(bz->rs, target);
    }

    if (!inverted)
      continue;
    condition = std::move(inverted);
    insts.pop_back();
    changed = true;
  }
  return changed;
}

std::any
InstructionEliminator::visitRV32_IMFunction(RV32IM_Function *function) {
  auto cacheStackReloads = [this](auto &insts) {
    std::vector<std::vector<std::pair<std::size_t, Register>>> runs, selected;
    std::unordered_map<int, std::size_t> active;
    auto finishSegment = [&] {
      auto best = std::ranges::max_element(runs, {}, std::ranges::size);
      if (best != runs.end() && best->size() >= 2)
        selected.push_back(std::move(*best));
      active.clear();
      runs.clear();
    };

    for (std::size_t i = 0; i < insts.size(); ++i) {
      auto *inst = insts[i].get();
      auto info = getInstInfo(inst);
      if (info.uses.contains(Register::t2) || info.defs.contains(Register::t2))
        return;
      if (auto *load = dynamic_cast<RV32IM_LwInst *>(inst);
          load && load->rs1 == Register::sp && load->imm % 4 == 0 &&
          (load->rd == Register::t0 || load->rd == Register::t1)) {
        auto [slot, inserted] = active.try_emplace(load->imm, runs.size());
        if (inserted)
          runs.emplace_back();
        runs[slot->second].emplace_back(i, load->rd);
      } else if (auto *store = dynamic_cast<RV32IM_SwInst *>(inst);
                 store && store->rs1 == Register::sp && store->imm % 4 == 0) {
        // End just this word's run; earlier reads still compete for t2.
        active.erase(store->imm);
      } else if (info.isBarrier || info.isBranch ||
                 info.defs.contains(Register::sp) ||
                 dynamic_cast<RV32IM_S_Inst *>(inst)) {
        finishSegment();
      }
    }
    finishSegment();
    if (selected.empty())
      return;

    // Keep each load's destination until forwardOperands can fold the copy.
    std::vector<std::unique_ptr<RV32IM_Inst>> out;
    out.reserve(insts.size() + selected.size());
    std::size_t next = 0;
    for (const auto &run : selected) {
      while (next < run.front().first)
        out.push_back(std::move(insts[next++]));
      auto *load = static_cast<RV32IM_LwInst *>(insts[next].get());
      load->rd = Register::t2;
      out.push_back(std::move(insts[next]));
      for (auto [i, rd] : run)
        insts[i] = std::make_unique<RV32IM_MvInst>(rd, Register::t2);
    }
    while (next < insts.size())
      out.push_back(std::move(insts[next++]));
    insts.swap(out);
  };

  auto deadOnEdge = findDeadOnEdge(*function);
  if (deadOnEdge.contains(Register::t2))
    for (auto &block : function->blocks)
      cacheStackReloads(block->insts);
  while (true) {
    bool changed = eliminate(function->insts);
    for (auto &block : function->blocks)
      changed |= eliminate(block->insts, deadOnEdge);
    changed |= fallThroughEliminate(*function);
    if (!changed)
      break;
    deadOnEdge = findDeadOnEdge(*function);
  }
  return {};
}

std::any
InstructionEliminator::visitRV32_IMBasicBlock(RV32IM_BasicBlock *block) {
  while (eliminate(block->insts)) {
  }
  return {};
}

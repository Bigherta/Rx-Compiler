#pragma once

#include "Assemble.hpp"
#include "AssembleBaseVisitor.hpp"
#include <ostream>

class AssemblePrinter : public AssembleBaseVisitor {
private:
  void print(Register reg) {
    switch (reg) {
    case Register::sp: {
      out << "sp";
      return;
    }
    case Register::t0: {
      out << "t0";
      return;
    }
    case Register::t1: {
      out << "t1";
      return;
    }
    case Register::t2: {
      out << "t2";
      return;
    }
    case Register::a0: {
      out << "a0";
      return;
    }
    case Register::a1: {
      out << "a1";
      return;
    }
    case Register::a2: {
      out << "a2";
      return;
    }
    case Register::a3: {
      out << "a3";
      return;
    }
    case Register::a4: {
      out << "a4";
      return;
    }
    case Register::a5: {
      out << "a5";
      return;
    }
    case Register::a6: {
      out << "a6";
      return;
    }
    case Register::a7: {
      out << "a7";
      return;
    }
    case Register::ra: {
      out << "ra";
      return;
    } break;
    }
  }

  std::any printBinary(const char *opcode, const RV32IM_R_Inst *inst) {
    out << "  " << opcode << " ";
    print(inst->rd);
    out << ", ";
    print(inst->rs1);
    out << ", ";
    print(inst->rs2);
    out << '\n';
    return {};
  }

  std::any printBinary(const char *opcode, const RV32IM_I_Inst *inst) {
    out << "  " << opcode << " ";
    print(inst->rd);
    out << ", ";
    print(inst->rs1);
    out << ", " << inst->imm << '\n';
    return {};
  }

  std::any printBranch(const char *opcode, const RV32IM_B_Inst *inst) {
    out << "  " << opcode << ' ';
    print(inst->rs1);
    out << ", ";
    print(inst->rs2);
    out << ", " << inst->label << '\n';
    return {};
  }

  std::any printBranchZero(const char *opcode, const RV32IM_BZ_Inst *inst) {
    out << "  " << opcode << " ";
    print(inst->rs);
    out << ", " << inst->label << '\n';
    return {};
  }

public:
  std::ostream &out;
  AssemblePrinter(std::ostream &out) : out(out) {}
  std::any visitRV32_IMAssemble(Assemble *assemble) override {
    out << ".text" << '\n';
    for (const auto &function : assemble->functions) {
      if (function->functionName == "main") {
        out << ".globl main" << '\n';
      }
      out << function->functionName << ":" << '\n';
      function->accept(this);
    }
    return {};
  }

  std::any visitRV32_IMFunction(RV32IM_Function *function) override {
    for (const auto &inst : function->insts) {
      inst->accept(this);
    }
    for (const auto &block : function->blocks) {
      out << block->blockName << ":\n";
      block->accept(this);
    }
    return {};
  }
  std::any visitRV32_IMBasicBlock(RV32IM_BasicBlock *block) override {
    for (const auto &inst : block->insts) {
      inst->accept(this);
    }
    return {};
  }

  std::any visitRV32_IMAddInst(RV32IM_AddInst *inst) override {
    return printBinary("add", inst);
  }
  std::any visitRV32_IMSubInst(RV32IM_SubInst *inst) override {
    return printBinary("sub", inst);
  }
  std::any visitRV32_IMSllInst(RV32IM_SllInst *inst) override {
    return printBinary("sll", inst);
  }
  std::any visitRV32_IMSltInst(RV32IM_SltInst *inst) override {
    return printBinary("slt", inst);
  }
  std::any visitRV32_IMSltuInst(RV32IM_SltuInst *inst) override {
    return printBinary("sltu", inst);
  }
  std::any visitRV32_IMXorInst(RV32IM_XorInst *inst) override {
    return printBinary("xor", inst);
  }
  std::any visitRV32_IMSrlInst(RV32IM_SrlInst *inst) override {
    return printBinary("srl", inst);
  }
  std::any visitRV32_IMSraInst(RV32IM_SraInst *inst) override {
    return printBinary("sra", inst);
  }
  std::any visitRV32_IMOrInst(RV32IM_OrInst *inst) override {
    return printBinary("or", inst);
  }
  std::any visitRV32_IMAndInst(RV32IM_AndInst *inst) override {
    return printBinary("and", inst);
  }

  std::any visitRV32_IMAddiInst(RV32IM_AddiInst *inst) override {
    return printBinary("addi", inst);
  }
  std::any visitRV32_IMSltiInst(RV32IM_SltiInst *inst) override {
    return printBinary("slti", inst);
  }
  std::any visitRV32_IMSltiuInst(RV32IM_SltiuInst *inst) override {
    return printBinary("sltiu", inst);
  }
  std::any visitRV32_IMXoriInst(RV32IM_XoriInst *inst) override {
    return printBinary("xori", inst);
  }
  std::any visitRV32_IMOriInst(RV32IM_OriInst *inst) override {
    return printBinary("ori", inst);
  }
  std::any visitRV32_IMAndiInst(RV32IM_AndiInst *inst) override {
    return printBinary("andi", inst);
  }
  std::any visitRV32_IMSlliInst(RV32IM_SlliInst *inst) override {
    return printBinary("slli", inst);
  }
  std::any visitRV32_IMSrliInst(RV32IM_SrliInst *inst) override {
    return printBinary("srli", inst);
  }
  std::any visitRV32_IMSraiInst(RV32IM_SraiInst *inst) override {
    return printBinary("srai", inst);
  }

  std::any visitRV32_IMLuiInst(RV32IM_LuiInst *) override { return {}; }
  std::any visitRV32_IMAuipcInst(RV32IM_AuipcInst *) override { return {}; }

  std::any visitRV32_IMJalInst(RV32IM_JalInst *) override { return {}; }
  std::any visitRV32_IMJalrInst(RV32IM_JalrInst *) override { return {}; }

  std::any visitRV32_IMBeqInst(RV32IM_BeqInst *) override { return {}; }
  std::any visitRV32_IMBneInst(RV32IM_BneInst *) override { return {}; }
  std::any visitRV32_IMBltInst(RV32IM_BltInst *inst) override {
    return printBranch("blt", inst);
  }
  std::any visitRV32_IMBgeInst(RV32IM_BgeInst *inst) override {
    return printBranch("bge", inst);
  }
  std::any visitRV32_IMBltuInst(RV32IM_BltuInst *) override { return {}; }
  std::any visitRV32_IMBgeuInst(RV32IM_BgeuInst *) override { return {}; }

  std::any visitRV32_IMLbInst(RV32IM_LbInst *) override { return {}; }
  std::any visitRV32_IMLhInst(RV32IM_LhInst *) override { return {}; }
  std::any visitRV32_IMLwInst(RV32IM_LwInst *inst) override {
    out << "  lw ";
    print(inst->rd);
    out << ", " << inst->imm << '(';
    print(inst->rs1);
    out << ")\n";
    return {};
  }
  std::any visitRV32_IMLbuInst(RV32IM_LbuInst *inst) override {
    out << "  lbu ";
    print(inst->rd);
    out << ", " << inst->imm << '(';
    print(inst->rs1);
    out << ")\n";
    return {};
  }
  std::any visitRV32_IMLhuInst(RV32IM_LhuInst *) override { return {}; }

  std::any visitRV32_IMSbInst(RV32IM_SbInst *inst) override {
    out << "  sb ";
    print(inst->rs2);
    out << ", " << inst->imm << '(';
    print(inst->rs1);
    out << ")\n";
    return {};
  }
  std::any visitRV32_IMShInst(RV32IM_ShInst *) override { return {}; }
  std::any visitRV32_IMSwInst(RV32IM_SwInst *inst) override {
    out << "  sw ";
    print(inst->rs2);
    out << ", " << inst->imm << '(';
    print(inst->rs1);
    out << ")\n";
    return {};
  }

  std::any visitRV32_IMMulInst(RV32IM_MulInst *inst) override {
    return printBinary("mul", inst);
  }
  std::any visitRV32_IMDivInst(RV32IM_DivInst *inst) override {
    return printBinary("div", inst);
  }
  std::any visitRV32_IMDivuInst(RV32IM_DivuInst *inst) override {
    return printBinary("divu", inst);
  }
  std::any visitRV32_IMRemInst(RV32IM_RemInst *inst) override {
    return printBinary("rem", inst);
  }
  std::any visitRV32_IMRemuInst(RV32IM_RemuInst *inst) override {
    return printBinary("remu", inst);
  }

  std::any visitRV32_IMNegInst(RV32IM_NegInst *inst) override {
    out << "  neg ";
    print(inst->rd);
    out << ", ";
    print(inst->rs);
    out << '\n';
    return {};
  }
  std::any visitRV32_IMNotInst(RV32IM_NotInst *inst) override {
    out << "  not ";
    print(inst->rd);
    out << ", ";
    print(inst->rs);
    out << '\n';
    return {};
  }
  std::any visitRV32_IMMvInst(RV32IM_MvInst *inst) override {
    out << "  mv ";
    print(inst->rd);
    out << ", ";
    print(inst->rs);
    out << '\n';
    return {};
  }
  std::any visitRV32_IMLiInst(RV32IM_LiInst *inst) override {
    out << "  li ";
    print(inst->rd);
    out << ", " << inst->imm << '\n';
    return {};
  }

  std::any visitRV32_IMBeqzInst(RV32IM_BeqzInst *inst) override {
    return printBranchZero("beqz", inst);
  }
  std::any visitRV32_IMBnezInst(RV32IM_BnezInst *inst) override {
    return printBranchZero("bnez", inst);
  }

  std::any visitRV32_IMJInst(RV32IM_JInst *inst) override {
    out << "  j " << inst->symbol << '\n';
    return {};
  }
  std::any visitRV32_IMCallInst(RV32IM_CallInst *inst) override {
    out << "  call " << inst->symbol << '\n';
    return {};
  }
  std::any visitRV32_IMRetInst(RV32IM_RetInst *) override {
    out << "  ret\n";
    return {};
  }
};

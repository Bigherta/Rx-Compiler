#include "Assemble.hpp"
#include "AssembleVisitor.hpp"

Location::Location(const Register &reg) : location(reg) {}

Location::Location(const std::size_t offset) : location(offset) {}

bool operator==(const Location &a, const Location &b) {
  return a.location == b.location;
}

bool operator!=(const Location &a, const Location &b) {
  return a.location != b.location;
}

const Register *Location::getRegister() const {
  return std::get_if<Register>(&location);
}

const std::size_t *Location::getOffset() const {
  return std::get_if<std::size_t>(&location);
}

std::size_t
std::hash<Location>::operator()(const Location &loc) const noexcept {
  return std::hash<decltype(loc.location)>{}(loc.location);
}

RV32IM_R_Inst::RV32IM_R_Inst(Register rs1, Register rs2, Register rd)
    : rs1(rs1), rs2(rs2), rd(rd) {}

RV32IM_AddInst::RV32IM_AddInst(Register rs1, Register rs2, Register rd)
    : RV32IM_R_Inst(rs1, rs2, rd) {}

RV32IM_SubInst::RV32IM_SubInst(Register rs1, Register rs2, Register rd)
    : RV32IM_R_Inst(rs1, rs2, rd) {}

RV32IM_SllInst::RV32IM_SllInst(Register rs1, Register rs2, Register rd)
    : RV32IM_R_Inst(rs1, rs2, rd) {}

RV32IM_SltInst::RV32IM_SltInst(Register rs1, Register rs2, Register rd)
    : RV32IM_R_Inst(rs1, rs2, rd) {}

RV32IM_SltuInst::RV32IM_SltuInst(Register rs1, Register rs2, Register rd)
    : RV32IM_R_Inst(rs1, rs2, rd) {}

RV32IM_XorInst::RV32IM_XorInst(Register rs1, Register rs2, Register rd)
    : RV32IM_R_Inst(rs1, rs2, rd) {}

RV32IM_SrlInst::RV32IM_SrlInst(Register rs1, Register rs2, Register rd)
    : RV32IM_R_Inst(rs1, rs2, rd) {}

RV32IM_SraInst::RV32IM_SraInst(Register rs1, Register rs2, Register rd)
    : RV32IM_R_Inst(rs1, rs2, rd) {}

RV32IM_OrInst::RV32IM_OrInst(Register rs1, Register rs2, Register rd)
    : RV32IM_R_Inst(rs1, rs2, rd) {}

RV32IM_AndInst::RV32IM_AndInst(Register rs1, Register rs2, Register rd)
    : RV32IM_R_Inst(rs1, rs2, rd) {}

RV32IM_I_Inst::RV32IM_I_Inst(Register rs1, int imm, Register rd)
    : rs1(rs1), imm(imm), rd(rd) {}

RV32IM_U_Inst::RV32IM_U_Inst(int imm, Register rd) : imm(imm), rd(rd) {}

RV32IM_LuiInst::RV32IM_LuiInst(int imm, Register rd) : RV32IM_U_Inst(imm, rd) {}

RV32IM_AuipcInst::RV32IM_AuipcInst(int imm, Register rd)
    : RV32IM_U_Inst(imm, rd) {}

RV32IM_J_Inst::RV32IM_J_Inst(Register rd, const std::string &label)
    : rd(rd), label(label) {}

RV32IM_JalInst::RV32IM_JalInst(Register rd, const std::string &label)
    : RV32IM_J_Inst(rd, label) {}

RV32IM_JalrInst::RV32IM_JalrInst(Register rs1, int imm, Register rd)
    : RV32IM_I_Inst(rs1, imm, rd) {}

RV32IM_B_Inst::RV32IM_B_Inst(Register rs1, Register rs2,
                             const std::string &label)
    : rs1(rs1), rs2(rs2), label(label) {}

RV32IM_BeqInst::RV32IM_BeqInst(Register rs1, Register rs2,
                               const std::string &label)
    : RV32IM_B_Inst(rs1, rs2, label) {}

RV32IM_BneInst::RV32IM_BneInst(Register rs1, Register rs2,
                               const std::string &label)
    : RV32IM_B_Inst(rs1, rs2, label) {}

RV32IM_BltInst::RV32IM_BltInst(Register rs1, Register rs2,
                               const std::string &label)
    : RV32IM_B_Inst(rs1, rs2, label) {}

RV32IM_BgeInst::RV32IM_BgeInst(Register rs1, Register rs2,
                               const std::string &label)
    : RV32IM_B_Inst(rs1, rs2, label) {}

RV32IM_BltuInst::RV32IM_BltuInst(Register rs1, Register rs2,
                                 const std::string &label)
    : RV32IM_B_Inst(rs1, rs2, label) {}

RV32IM_BgeuInst::RV32IM_BgeuInst(Register rs1, Register rs2,
                                 const std::string &label)
    : RV32IM_B_Inst(rs1, rs2, label) {}

RV32IM_LbInst::RV32IM_LbInst(Register rs1, int imm, Register rd)
    : RV32IM_I_Inst(rs1, imm, rd) {}

RV32IM_LhInst::RV32IM_LhInst(Register rs1, int imm, Register rd)
    : RV32IM_I_Inst(rs1, imm, rd) {}

RV32IM_LwInst::RV32IM_LwInst(Register rs1, int imm, Register rd)
    : RV32IM_I_Inst(rs1, imm, rd) {}

RV32IM_LbuInst::RV32IM_LbuInst(Register rs1, int imm, Register rd)
    : RV32IM_I_Inst(rs1, imm, rd) {}

RV32IM_LhuInst::RV32IM_LhuInst(Register rs1, int imm, Register rd)
    : RV32IM_I_Inst(rs1, imm, rd) {}

RV32IM_S_Inst::RV32IM_S_Inst(Register rs1, Register rs2, int imm)
    : rs2(rs2), imm(imm), rs1(rs1) {}

RV32IM_SbInst::RV32IM_SbInst(Register rs1, Register rs2, int imm)
    : RV32IM_S_Inst(rs1, rs2, imm) {}

RV32IM_ShInst::RV32IM_ShInst(Register rs1, Register rs2, int imm)
    : RV32IM_S_Inst(rs1, rs2, imm) {}

RV32IM_SwInst::RV32IM_SwInst(Register rs1, Register rs2, int imm)
    : RV32IM_S_Inst(rs1, rs2, imm) {}

RV32IM_MulInst::RV32IM_MulInst(Register rs1, Register rs2, Register rd)
    : RV32IM_R_Inst(rs1, rs2, rd) {}

RV32IM_DivInst::RV32IM_DivInst(Register rs1, Register rs2, Register rd)
    : RV32IM_R_Inst(rs1, rs2, rd) {}

RV32IM_DivuInst::RV32IM_DivuInst(Register rs1, Register rs2, Register rd)
    : RV32IM_R_Inst(rs1, rs2, rd) {}

RV32IM_RemInst::RV32IM_RemInst(Register rs1, Register rs2, Register rd)
    : RV32IM_R_Inst(rs1, rs2, rd) {}

RV32IM_RemuInst::RV32IM_RemuInst(Register rs1, Register rs2, Register rd)
    : RV32IM_R_Inst(rs1, rs2, rd) {}

RV32IM_NegInst::RV32IM_NegInst(Register rd, Register rs) : rd(rd), rs(rs) {}

RV32IM_NotInst::RV32IM_NotInst(Register rd, Register rs) : rd(rd), rs(rs) {}

RV32IM_MvInst::RV32IM_MvInst(Register rd, Register rs) : rd(rd), rs(rs) {}

RV32IM_LiInst::RV32IM_LiInst(Register rd, int imm) : rd(rd), imm(imm) {}

RV32IM_BZ_Inst::RV32IM_BZ_Inst(Register rs, const std::string &label)
    : rs(rs), label(label) {}

RV32IM_BeqzInst::RV32IM_BeqzInst(Register rs, const std::string &label)
    : RV32IM_BZ_Inst(rs, label) {}

RV32IM_BnezInst::RV32IM_BnezInst(Register rs, const std::string &label)
    : RV32IM_BZ_Inst(rs, label) {}

RV32IM_JInst::RV32IM_JInst(const std::string &symbol) : symbol(symbol) {}

RV32IM_CallInst::RV32IM_CallInst(const std::string &symbol) : symbol(symbol) {}

RV32IM_BasicBlock::RV32IM_BasicBlock(const std::string &name)
    : blockName(name) {}

RV32IM_Function::RV32IM_Function(const std::string &name)
    : functionName(name) {}

std::any Assemble::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMAssemble(this);
}

std::any RV32IM_Function::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMFunction(this);
}

std::any RV32IM_BasicBlock::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMBasicBlock(this);
}

std::any RV32IM_AddInst::accept(AssembleVisitor *visitor) { return visitor->visitRV32_IMAddInst(this); }
std::any RV32IM_SubInst::accept(AssembleVisitor *visitor) { return visitor->visitRV32_IMSubInst(this); }
std::any RV32IM_SllInst::accept(AssembleVisitor *visitor) { return visitor->visitRV32_IMSllInst(this); }
std::any RV32IM_SltInst::accept(AssembleVisitor *visitor) { return visitor->visitRV32_IMSltInst(this); }
std::any RV32IM_SltuInst::accept(AssembleVisitor *visitor) { return visitor->visitRV32_IMSltuInst(this); }
std::any RV32IM_XorInst::accept(AssembleVisitor *visitor) { return visitor->visitRV32_IMXorInst(this); }
std::any RV32IM_SrlInst::accept(AssembleVisitor *visitor) { return visitor->visitRV32_IMSrlInst(this); }
std::any RV32IM_SraInst::accept(AssembleVisitor *visitor) { return visitor->visitRV32_IMSraInst(this); }
std::any RV32IM_OrInst::accept(AssembleVisitor *visitor) { return visitor->visitRV32_IMOrInst(this); }
std::any RV32IM_AndInst::accept(AssembleVisitor *visitor) { return visitor->visitRV32_IMAndInst(this); }

std::any RV32IM_AddiInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMAddiInst(this);
}

std::any RV32IM_SltiInst::accept(AssembleVisitor *visitor) { return visitor->visitRV32_IMSltiInst(this); }
std::any RV32IM_SltiuInst::accept(AssembleVisitor *visitor) { return visitor->visitRV32_IMSltiuInst(this); }
std::any RV32IM_XoriInst::accept(AssembleVisitor *visitor) { return visitor->visitRV32_IMXoriInst(this); }
std::any RV32IM_OriInst::accept(AssembleVisitor *visitor) { return visitor->visitRV32_IMOriInst(this); }
std::any RV32IM_AndiInst::accept(AssembleVisitor *visitor) { return visitor->visitRV32_IMAndiInst(this); }
std::any RV32IM_SlliInst::accept(AssembleVisitor *visitor) { return visitor->visitRV32_IMSlliInst(this); }
std::any RV32IM_SrliInst::accept(AssembleVisitor *visitor) { return visitor->visitRV32_IMSrliInst(this); }
std::any RV32IM_SraiInst::accept(AssembleVisitor *visitor) { return visitor->visitRV32_IMSraiInst(this); }

std::any RV32IM_LuiInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMLuiInst(this);
}

std::any RV32IM_AuipcInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMAuipcInst(this);
}

std::any RV32IM_JalInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMJalInst(this);
}

std::any RV32IM_JalrInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMJalrInst(this);
}

std::any RV32IM_MulInst::accept(AssembleVisitor *visitor) { return visitor->visitRV32_IMMulInst(this); }
std::any RV32IM_DivInst::accept(AssembleVisitor *visitor) { return visitor->visitRV32_IMDivInst(this); }
std::any RV32IM_DivuInst::accept(AssembleVisitor *visitor) { return visitor->visitRV32_IMDivuInst(this); }
std::any RV32IM_RemInst::accept(AssembleVisitor *visitor) { return visitor->visitRV32_IMRemInst(this); }
std::any RV32IM_RemuInst::accept(AssembleVisitor *visitor) { return visitor->visitRV32_IMRemuInst(this); }

std::any RV32IM_LbInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMLbInst(this);
}

std::any RV32IM_LhInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMLhInst(this);
}

std::any RV32IM_LwInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMLwInst(this);
}

std::any RV32IM_LbuInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMLbuInst(this);
}

std::any RV32IM_LhuInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMLhuInst(this);
}

std::any RV32IM_SwInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMSwInst(this);
}

std::any RV32IM_SbInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMSbInst(this);
}

std::any RV32IM_ShInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMShInst(this);
}

std::any RV32IM_NegInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMNegInst(this);
}

std::any RV32IM_NotInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMNotInst(this);
}

std::any RV32IM_MvInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMMvInst(this);
}

std::any RV32IM_LiInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMLiInst(this);
}

std::any RV32IM_BeqInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMBeqInst(this);
}

std::any RV32IM_BneInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMBneInst(this);
}

std::any RV32IM_BltInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMBltInst(this);
}

std::any RV32IM_BgeInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMBgeInst(this);
}

std::any RV32IM_BltuInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMBltuInst(this);
}

std::any RV32IM_BgeuInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMBgeuInst(this);
}

std::any RV32IM_BeqzInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMBeqzInst(this);
}

std::any RV32IM_BnezInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMBnezInst(this);
}

std::any RV32IM_JInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMJInst(this);
}

std::any RV32IM_CallInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMCallInst(this);
}

std::any RV32IM_RetInst::accept(AssembleVisitor *visitor) {
  return visitor->visitRV32_IMRetInst(this);
}

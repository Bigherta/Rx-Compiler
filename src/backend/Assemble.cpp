#include "Assemble.hpp"
#include "AssembleVisitor.hpp"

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

#pragma once

#include "Assemble.hpp"
#include <any>

class AssembleVisitor {
public:
  virtual ~AssembleVisitor() = default;

  virtual std::any visitRV32_IMAssemble(Assemble *) = 0;

  virtual std::any visitRV32_IMBasicBlock(RV32IM_BasicBlock *) = 0;
  virtual std::any visitRV32_IMFunction(RV32IM_Function *) = 0;

  virtual std::any visitRV32_IMAddInst(RV32IM_AddInst *) = 0;
  virtual std::any visitRV32_IMSubInst(RV32IM_SubInst *) = 0;
  virtual std::any visitRV32_IMSllInst(RV32IM_SllInst *) = 0;
  virtual std::any visitRV32_IMSltInst(RV32IM_SltInst *) = 0;
  virtual std::any visitRV32_IMSltuInst(RV32IM_SltuInst *) = 0;
  virtual std::any visitRV32_IMXorInst(RV32IM_XorInst *) = 0;
  virtual std::any visitRV32_IMSrlInst(RV32IM_SrlInst *) = 0;
  virtual std::any visitRV32_IMSraInst(RV32IM_SraInst *) = 0;
  virtual std::any visitRV32_IMOrInst(RV32IM_OrInst *) = 0;
  virtual std::any visitRV32_IMAndInst(RV32IM_AndInst *) = 0;

  virtual std::any visitRV32_IMAddiInst(RV32IM_AddiInst *) = 0;
  virtual std::any visitRV32_IMSltiInst(RV32IM_SltiInst *) = 0;
  virtual std::any visitRV32_IMSltiuInst(RV32IM_SltiuInst *) = 0;
  virtual std::any visitRV32_IMXoriInst(RV32IM_XoriInst *) = 0;
  virtual std::any visitRV32_IMOriInst(RV32IM_OriInst *) = 0;
  virtual std::any visitRV32_IMAndiInst(RV32IM_AndiInst *) = 0;
  virtual std::any visitRV32_IMSlliInst(RV32IM_SlliInst *) = 0;
  virtual std::any visitRV32_IMSrliInst(RV32IM_SrliInst *) = 0;
  virtual std::any visitRV32_IMSraiInst(RV32IM_SraiInst *) = 0;

  virtual std::any visitRV32_IMLuiInst(RV32IM_LuiInst *) = 0;
  virtual std::any visitRV32_IMAuipcInst(RV32IM_AuipcInst *) = 0;

  virtual std::any visitRV32_IMJalInst(RV32IM_JalInst *) = 0;
  virtual std::any visitRV32_IMJalrInst(RV32IM_JalrInst *) = 0;

  virtual std::any visitRV32_IMBeqInst(RV32IM_BeqInst *) = 0;
  virtual std::any visitRV32_IMBneInst(RV32IM_BneInst *) = 0;
  virtual std::any visitRV32_IMBltInst(RV32IM_BltInst *) = 0;
  virtual std::any visitRV32_IMBgeInst(RV32IM_BgeInst *) = 0;
  virtual std::any visitRV32_IMBltuInst(RV32IM_BltuInst *) = 0;
  virtual std::any visitRV32_IMBgeuInst(RV32IM_BgeuInst *) = 0;

  virtual std::any visitRV32_IMLbInst(RV32IM_LbInst *) = 0;
  virtual std::any visitRV32_IMLhInst(RV32IM_LhInst *) = 0;
  virtual std::any visitRV32_IMLwInst(RV32IM_LwInst *) = 0;
  virtual std::any visitRV32_IMLbuInst(RV32IM_LbuInst *) = 0;
  virtual std::any visitRV32_IMLhuInst(RV32IM_LhuInst *) = 0;

  virtual std::any visitRV32_IMSbInst(RV32IM_SbInst *) = 0;
  virtual std::any visitRV32_IMShInst(RV32IM_ShInst *) = 0;
  virtual std::any visitRV32_IMSwInst(RV32IM_SwInst *) = 0;

  virtual std::any visitRV32_IMMulInst(RV32IM_MulInst *) = 0;
  virtual std::any visitRV32_IMDivInst(RV32IM_DivInst *) = 0;
  virtual std::any visitRV32_IMDivuInst(RV32IM_DivuInst *) = 0;
  virtual std::any visitRV32_IMRemInst(RV32IM_RemInst *) = 0;
  virtual std::any visitRV32_IMRemuInst(RV32IM_RemuInst *) = 0;

  virtual std::any visitRV32_IMNegInst(RV32IM_NegInst *) = 0;
  virtual std::any visitRV32_IMNotInst(RV32IM_NotInst *) = 0;
  virtual std::any visitRV32_IMMvInst(RV32IM_MvInst *) = 0;
  virtual std::any visitRV32_IMLiInst(RV32IM_LiInst *) = 0;

  virtual std::any visitRV32_IMBeqzInst(RV32IM_BeqzInst *) = 0;
  virtual std::any visitRV32_IMBnezInst(RV32IM_BnezInst *) = 0;

  virtual std::any visitRV32_IMJInst(RV32IM_JInst *) = 0;
  virtual std::any visitRV32_IMCallInst(RV32IM_CallInst *) = 0;
  virtual std::any visitRV32_IMRetInst(RV32IM_RetInst *) = 0;
};

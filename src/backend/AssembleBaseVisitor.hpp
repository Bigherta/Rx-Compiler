#pragma once

#include "Assemble.hpp"
#include "AssembleVisitor.hpp"

// Visits do nothing by default, so each pass can override only what it needs.
class AssembleBaseVisitor : public AssembleVisitor {
public:
  std::any visitRV32_IMAssemble(Assemble *assemble) override{
    for (auto &function: assemble->functions){
        function->accept(this);
    }
    return {};
  }

  std::any visitRV32_IMBasicBlock(RV32IM_BasicBlock *) override { return {}; }
  std::any visitRV32_IMFunction(RV32IM_Function *) override { return {}; }

  std::any visitRV32_IMAddInst(RV32IM_AddInst *) override { return {}; }
  std::any visitRV32_IMSubInst(RV32IM_SubInst *) override { return {}; }
  std::any visitRV32_IMSllInst(RV32IM_SllInst *) override { return {}; }
  std::any visitRV32_IMSltInst(RV32IM_SltInst *) override { return {}; }
  std::any visitRV32_IMSltuInst(RV32IM_SltuInst *) override { return {}; }
  std::any visitRV32_IMXorInst(RV32IM_XorInst *) override { return {}; }
  std::any visitRV32_IMSrlInst(RV32IM_SrlInst *) override { return {}; }
  std::any visitRV32_IMSraInst(RV32IM_SraInst *) override { return {}; }
  std::any visitRV32_IMOrInst(RV32IM_OrInst *) override { return {}; }
  std::any visitRV32_IMAndInst(RV32IM_AndInst *) override { return {}; }

  std::any visitRV32_IMAddiInst(RV32IM_AddiInst *) override { return {}; }
  std::any visitRV32_IMSltiInst(RV32IM_SltiInst *) override { return {}; }
  std::any visitRV32_IMSltiuInst(RV32IM_SltiuInst *) override { return {}; }
  std::any visitRV32_IMXoriInst(RV32IM_XoriInst *) override { return {}; }
  std::any visitRV32_IMOriInst(RV32IM_OriInst *) override { return {}; }
  std::any visitRV32_IMAndiInst(RV32IM_AndiInst *) override { return {}; }
  std::any visitRV32_IMSlliInst(RV32IM_SlliInst *) override { return {}; }
  std::any visitRV32_IMSrliInst(RV32IM_SrliInst *) override { return {}; }
  std::any visitRV32_IMSraiInst(RV32IM_SraiInst *) override { return {}; }

  std::any visitRV32_IMLuiInst(RV32IM_LuiInst *) override { return {}; }
  std::any visitRV32_IMAuipcInst(RV32IM_AuipcInst *) override { return {}; }

  std::any visitRV32_IMJalInst(RV32IM_JalInst *) override { return {}; }
  std::any visitRV32_IMJalrInst(RV32IM_JalrInst *) override { return {}; }

  std::any visitRV32_IMBeqInst(RV32IM_BeqInst *) override { return {}; }
  std::any visitRV32_IMBneInst(RV32IM_BneInst *) override { return {}; }
  std::any visitRV32_IMBltInst(RV32IM_BltInst *) override { return {}; }
  std::any visitRV32_IMBgeInst(RV32IM_BgeInst *) override { return {}; }
  std::any visitRV32_IMBltuInst(RV32IM_BltuInst *) override { return {}; }
  std::any visitRV32_IMBgeuInst(RV32IM_BgeuInst *) override { return {}; }

  std::any visitRV32_IMLbInst(RV32IM_LbInst *) override { return {}; }
  std::any visitRV32_IMLhInst(RV32IM_LhInst *) override { return {}; }
  std::any visitRV32_IMLwInst(RV32IM_LwInst *) override { return {}; }
  std::any visitRV32_IMLbuInst(RV32IM_LbuInst *) override { return {}; }
  std::any visitRV32_IMLhuInst(RV32IM_LhuInst *) override { return {}; }

  std::any visitRV32_IMSbInst(RV32IM_SbInst *) override { return {}; }
  std::any visitRV32_IMShInst(RV32IM_ShInst *) override { return {}; }
  std::any visitRV32_IMSwInst(RV32IM_SwInst *) override { return {}; }

  std::any visitRV32_IMMulInst(RV32IM_MulInst *) override { return {}; }
  std::any visitRV32_IMDivInst(RV32IM_DivInst *) override { return {}; }
  std::any visitRV32_IMDivuInst(RV32IM_DivuInst *) override { return {}; }
  std::any visitRV32_IMRemInst(RV32IM_RemInst *) override { return {}; }
  std::any visitRV32_IMRemuInst(RV32IM_RemuInst *) override { return {}; }

  std::any visitRV32_IMNegInst(RV32IM_NegInst *) override { return {}; }
  std::any visitRV32_IMNotInst(RV32IM_NotInst *) override { return {}; }
  std::any visitRV32_IMMvInst(RV32IM_MvInst *) override { return {}; }
  std::any visitRV32_IMLiInst(RV32IM_LiInst *) override { return {}; }

  std::any visitRV32_IMBeqzInst(RV32IM_BeqzInst *) override { return {}; }
  std::any visitRV32_IMBnezInst(RV32IM_BnezInst *) override { return {}; }

  std::any visitRV32_IMJInst(RV32IM_JInst *) override { return {}; }
  std::any visitRV32_IMCallInst(RV32IM_CallInst *) override { return {}; }
  std::any visitRV32_IMRetInst(RV32IM_RetInst *) override { return {}; }
};

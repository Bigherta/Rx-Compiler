#include "LiveAnalyzer.hpp"

std::any LiveAnalyzer::visitAllocaInst(AllocaInst *inst) {
  instInfo[inst].def = inst->ptrSSA.SSAName;
  stackOnly.emplace(inst->ptrSSA.SSAName);
  return {};
}

std::any LiveAnalyzer::visitLoadInst(LoadInst *inst) {
  auto &info = instInfo[inst];
  info.addUse(inst->ptrSSA);
  info.def = inst->resultSSA.SSAName;
  markStackOnlyIfAggregate(inst->resultSSA, *inst->loadType);
  return {};
}

std::any LiveAnalyzer::visitStoreInst(StoreInst *inst) {
  auto &info = instInfo[inst];
  info.addUse(inst->ptrSSA);
  info.addUse(inst->storeValue);
  return {};
}

std::any LiveAnalyzer::visitBinaryInst(BinaryInst *inst) {
  auto &info = instInfo[inst];
  info.addUse(inst->leftChild);
  info.addUse(inst->rightChild);
  info.def = inst->resultPtr.SSAName;
  return {};
}

std::any LiveAnalyzer::visitICmpInst(ICmpInst *inst) {
  auto &info = instInfo[inst];
  info.addUse(inst->leftChild);
  info.addUse(inst->rightChild);
  info.def = inst->resultPtr.SSAName;
  return {};
}

std::any LiveAnalyzer::visitCastInst(CastInst *inst) {
  auto &info = instInfo[inst];
  info.addUse(inst->castObj);
  info.def = inst->resultPtr.SSAName;
  return {};
}

std::any LiveAnalyzer::visitCallInst(CallInst *inst) {
  auto &info = instInfo[inst];
  for (const auto &[type, param] : inst->params) {
    info.addUse(param);
  }
  if (inst->resultPtr) {
    info.def = inst->resultPtr->SSAName;
    markStackOnlyIfAggregate(*inst->resultPtr, *inst->resultType);
  }
  return {};
}

std::any LiveAnalyzer::visitGEPInst(GEPInst *inst) {
  auto &info = instInfo[inst];
  info.addUse(inst->initialPtr);
  for (const auto &index : inst->indexOfElements) {
    info.addUse(index);
  }
  info.def = inst->resultPtr.SSAName;
  return {};
}

std::any LiveAnalyzer::visitInsertvalueInst(InsertvalueInst *inst) {
  auto &info = instInfo[inst];
  info.addUse(inst->aggregatePtr);
  info.addUse(inst->newElementValue);
  info.def = inst->resultPtr.SSAName;
  stackOnly.emplace(inst->resultPtr.SSAName);
  return {};
}

std::any LiveAnalyzer::visitExtractvalueInst(ExtractvalueInst *inst) {
  auto &info = instInfo[inst];
  info.addUse(inst->aggregateValue);
  info.def = inst->resultPtr.SSAName;
  markStackOnlyIfAggregate(inst->resultPtr, *inst->extractType);
  return {};
}

std::any LiveAnalyzer::visitBrInst(BrInst *) { return {}; }

std::any LiveAnalyzer::visitCondInst(CondInst *inst) {
  instInfo[inst].addUse(inst->cond);
  return {};
}

std::any LiveAnalyzer::visitReturnInst(ReturnInst *inst) {
  if (inst->returnValue) {
    instInfo[inst].addUse(*inst->returnValue);
  }
  return {};
}

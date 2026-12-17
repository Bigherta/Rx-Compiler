#pragma once

#include "Assemble.hpp"
#include "IRGenerator.hpp"
#include "LiveAnalyzer.hpp"
#include "RegisterAllocator.hpp"
#include <array>
#include <bitset>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class RegisterSet {
  std::bitset<32> registerSet;

public:
  RegisterSet() = default;
  RegisterSet(const std::vector<Register> &registers) {
    for (auto &reg : registers) {
      registerSet.set(static_cast<std::size_t>(reg));
    }
  }
  RegisterSet(const RegisterSet &other) = default;
  RegisterSet &operator=(const RegisterSet &other) = default;
  RegisterSet(const std::bitset<32> &set) : registerSet(set) {}

  operator std::bitset<32>() const { return registerSet; }

  void insert(Register reg) { registerSet.set(static_cast<std::size_t>(reg)); }
  void erase(Register reg) { registerSet.reset(static_cast<std::size_t>(reg)); }
  bool contains(Register reg) const {
    return registerSet.test(static_cast<std::size_t>(reg));
  }
  std::size_t count() const { return registerSet.count(); }
  bool empty() const { return registerSet.none(); }

  RegisterSet operator|(const RegisterSet &other) const {
    return registerSet | other.registerSet;
  }
  RegisterSet operator&(const RegisterSet &other) const {
    return registerSet & other.registerSet;
  }
  RegisterSet operator-(const RegisterSet &other) const {
    return registerSet & ~other.registerSet;
  }

  RegisterSet &operator|=(const RegisterSet &other) {
    registerSet |= other.registerSet;
    return *this;
  }
  RegisterSet &operator&=(const RegisterSet &other) {
    registerSet &= other.registerSet;
    return *this;
  }

  bool operator==(const RegisterSet &other) const = default;

  void forEach(auto &&func) const {
    for (std::size_t i = 0; i < registerSet.size(); ++i) {
      if (registerSet.test(i)) {
        std::invoke(func, static_cast<Register>(i));
      }
    }
  }
};

struct FunctionInfo {
  std::unordered_map<std::string, Register> registerMap;

  // Clobber.
  RegisterSet localClobber;
  RegisterSet clobber;

  // Register information among call instructions.
  std::unordered_map<CallInst *, RegisterSet> liveAcross;
  std::unordered_map<CallInst *, RegisterSet> saveSet;

  std::unordered_set<FunctionModule *> callees;

  // Calling convention.
  std::vector<Location> parameters;
  std::optional<Register> returnReg;
  bool hasSRet = false;
  std::size_t stackArgSize = 0;
};

class RegisterManager {
private:
  std::unordered_map<std::string, FunctionModule *> functionByName;
  inline static const std::vector<Register> externRegisters{
      Register::ra, Register::t0, Register::t1, Register::t2,
      Register::t3, Register::t4, Register::t5, Register::t6,
      Register::a0, Register::a1, Register::a2, Register::a3,
      Register::a4, Register::a5, Register::a6, Register::a7};

public:
  std::unordered_map<FunctionModule *, FunctionInfo> allocateResult;
  IRModules *modules;
  explicit RegisterManager(IRModules &modules) : modules(&modules) {
    for (const auto &function : modules.functions) {
      functionByName.emplace(function->functionName, function.get());
    }
  }

  void allocateRegister(FunctionModule *function) {
    auto &info = allocateResult[function];
    if (function->state == functionState::Declared) {
      info.localClobber = externRegisters;
      info.clobber = info.localClobber;
      return;
    }

    LiveAnalyzer analyzer(*function);
    LinearScanRegisterAllocator allocator;
    auto &intervals = analyzer.getIntervals();
    allocator.linearScanRegisterAllocate(intervals, analyzer.getStackOnly());
    for (const auto &[name, interval] : intervals) {
      if (interval.regId) {
        info.registerMap.emplace(name, *interval.regId);
        info.localClobber.insert(*interval.regId);
      }
    }
    info.clobber = info.localClobber;

    // Use the final register map to exclude spilled values at each call.
    for (const auto &[call, names] : analyzer.getLiveAcrossCalls()) {
      info.callees.emplace(functionByName.at(call->calleeName));
      auto &liveRegs = info.liveAcross[call];
      for (const auto &name : names) {
        if (auto it = info.registerMap.find(name);
            it != info.registerMap.end()) {
          liveRegs.insert(it->second);
        }
      }
    }
  }

  void generateCallingConvention() {
    for (auto &[function, info] : allocateResult) {
      if (function->state == functionState::Declared) {
        // Each RV32 runtime argument occupies one word.
        static constexpr std::array argRegs{
            Register::a0, Register::a1, Register::a2, Register::a3,
            Register::a4, Register::a5, Register::a6, Register::a7};
        for (std::size_t i = 0; i < function->paramTypes.size(); ++i) {
          if (i < argRegs.size()) {
            info.parameters.emplace_back(argRegs[i]);
          } else {
            info.parameters.emplace_back(info.stackArgSize);
            info.stackArgSize += 4;
          }
        }
        if (function->returnType->kind != llvmTypeKind::Void) {
          info.returnReg = Register::a0;
        }
        continue;
      }
      const auto &result = *function->returnType;
      const bool aggregate = result.kind == llvmTypeKind::Array ||
                             result.kind == llvmTypeKind::Struct;
      // The caller's result pointer precedes all explicit stack arguments.
      info.hasSRet = aggregate && modules->layout(result).size != 0;
      info.stackArgSize = info.hasSRet ? 4 : 0;
      for (const auto &[type, param] : function->paramTypes) {
        if (info.registerMap.contains(param.SSAName)) {
          info.parameters.emplace_back(info.registerMap.at(param.SSAName));
        } else {
          if (modules->layout(*type).size) {
            info.parameters.emplace_back(info.stackArgSize);
            info.stackArgSize += 4;
          }
        }
      }
      if (!aggregate && result.kind != llvmTypeKind::Void) {
        std::array<std::size_t, 32> frequency{};
        for (const auto &[name, block] : function->basicBlocks) {
          auto *ret = dynamic_cast<ReturnInst *>(block->terminator.get());
          if (!ret || !ret->returnValue) {
            continue;
          }
          auto *ssa = std::get_if<Operand::SSA>(&ret->returnValue->operand);
          if (!ssa) {
            continue;
          }
          if (auto it = info.registerMap.find(ssa->SSAName);
              it != info.registerMap.end()) {
            ++frequency[static_cast<std::size_t>(it->second)];
          }
        }
        std::size_t maxUsedTimes = 0;
        Register maxUsedReg = Register::t0;
        for (std::size_t i = 0; i < 32; ++i) {
          if (frequency[i] > maxUsedTimes) {
            maxUsedReg = static_cast<Register>(i);
            maxUsedTimes = frequency[i];
          }
        }
        info.returnReg = maxUsedReg;
      } else {
        info.returnReg = std::nullopt;
      }
    }
  }

  void solveSaveRegs() {
    while (true) {
      auto changed = false;
      for (const auto &function : modules->functions) {
        auto &info = allocateResult.at(function.get());
        auto old = info.clobber;
        for (auto *callee : info.callees) {
          info.clobber |= allocateResult.at(callee).clobber;
        }
        changed |= old != info.clobber;
      }
      if (!changed)
        break;
    }
    for (const auto &function : modules->functions) {
      auto &info = allocateResult.at(function.get());
      for (const auto &[call, liveRegs] : info.liveAcross) {
        auto *callee = functionByName.at(call->calleeName);
        info.saveSet[call] = liveRegs & allocateResult.at(callee).clobber;
      }
    }
  }

  RegisterSet getMainSaveRegs() const {
    const auto &info = allocateResult.at(functionByName.at("main"));
    RegisterSet callSaveRegs =
        std::vector{Register::s0, Register::s1, Register::s2,  Register::s3,
                    Register::s4, Register::s5, Register::s6,  Register::s7,
                    Register::s8, Register::s9, Register::s10, Register::s11};
    return (info.clobber & callSaveRegs) |
           RegisterSet(std::vector{Register::ra});
  }

  auto *getFunctionByName(const std::string &name) const {
    return functionByName.contains(name) ? functionByName.at(name) : nullptr;
  }
};

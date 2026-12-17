#pragma once

#include "Assemble.hpp"
#include "LiveAnalyzer.hpp"
#include <algorithm>
#include <deque>
#include <iterator>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

class LinearScanRegisterAllocator {
  std::deque<Register> registerPool;

public:
  LinearScanRegisterAllocator()
      : registerPool{Register::t3, Register::t4, Register::t5,  Register::t6,
                     Register::a0, Register::a1, Register::a2,  Register::a3,
                     Register::a4, Register::a5, Register::a6,  Register::a7,
                     Register::s0, Register::s1, Register::s2,  Register::s3,
                     Register::s4, Register::s5, Register::s6,  Register::s7,
                     Register::s8, Register::s9, Register::s10, Register::s11} {
  }

  // LiveAnalyzer guarantees that every interval has at least one range.
  void linearScanRegisterAllocate(
      std::unordered_map<std::string, LiveInterval> &intervals,
      const std::unordered_set<std::string> &stackOnly = {}) const {
    std::deque<Register> freeRegs = registerPool;
    // Use SSA names to break ties between intervals with the same start.
    std::vector<std::pair<int, std::string>> order;
    std::set<std::pair<int, std::string>> active;
    order.reserve(intervals.size());
    for (auto &[name, interval] : intervals) {
      interval.regId.reset();
      if (!stackOnly.contains(name)) {
        order.emplace_back(interval.startPoint(), name);
      }
    }
    std::sort(order.begin(), order.end());

    auto expireOldIntervals = [&](int start) {
      // A range [start, end) frees its register at position end.
      while (!active.empty() && active.begin()->first <= start) {
        auto expired = active.begin();
        freeRegs.push_front(*intervals.at(expired->second).regId);
        active.erase(expired);
      }
    };
    auto spillAtInterval = [&](LiveInterval &current) {
      auto victim = std::prev(active.end());
      if (victim->first <= current.endPoint()) {
        return;
      }
      auto &previous = intervals.at(victim->second);
      current.regId = previous.regId;
      previous.regId.reset();
      active.erase(victim);
    };

    for (const auto &[start, name] : order) {
      expireOldIntervals(start);
      auto &current = intervals.at(name);
      if (freeRegs.empty()) {
        spillAtInterval(current);
      } else {
        auto pick = freeRegs.begin();
        if (current.crossCall) {
          // Prefer the highest-numbered free s register over t3 through t6.
          for (auto it = freeRegs.begin(); it != freeRegs.end(); ++it) {
            if (*it >= Register::t3)
              continue;
            if (*pick >= Register::t3 || *it > *pick)
              pick = it;
          }
        }
        current.regId = *pick;
        freeRegs.erase(pick);
      }
      if (current.regId) {
        active.emplace(current.endPoint(), name);
      }
    }
  }
};

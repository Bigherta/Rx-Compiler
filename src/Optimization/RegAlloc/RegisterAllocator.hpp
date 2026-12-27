#pragma once

#include "AsmProgram.hpp"
#include "LiveAnalyzer.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

class LinearScanRegisterAllocator {
  static constexpr std::array registerPool{
      Register::t3, Register::t4, Register::t5,  Register::t6, Register::a0,
      Register::a1, Register::a2, Register::a3,  Register::a4, Register::a5,
      Register::a6, Register::a7, Register::s0,  Register::s1, Register::s2,
      Register::s3, Register::s4, Register::s5,  Register::s6, Register::s7,
      Register::s8, Register::s9, Register::s10, Register::s11};

  static bool intersects(const LiveInterval &current,
                         const LiveInterval &other) {
    const auto &a = current.liveRanges;
    const auto &b = other.liveRanges;
    std::size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
      if (a[i].endPoint <= b[j].startPoint)
        ++i;
      else if (b[j].endPoint <= a[i].startPoint)
        ++j;
      else
        return true;
    }
    return false;
  }

public:
  // LiveAnalyzer guarantees that every interval has at least one range.
  void linearScanRegisterAllocate(
      std::unordered_map<std::string, LiveInterval> &intervals,
      const std::unordered_set<std::string> &stackOnly = {}) const {
    // Availability depends on the current interval, so keep only the
    // preference order across iterations, with each register listed once.
    auto regOrder = registerPool;
    // Use SSA names to break ties between intervals with the same start.
    std::vector<std::pair<int, std::string>> unhandled;
    unhandled.reserve(intervals.size());
    std::set<std::pair<int, std::string>> assigned;
    struct Conflict {
      const LiveInterval *owner = nullptr;
      std::size_t count = 0;
    };
    std::array<Conflict, 32> conflicts{};
    auto conflictFor = [&](Register reg) -> Conflict & {
      return conflicts[static_cast<std::size_t>(reg)];
    };

    for (auto &[name, interval] : intervals) {
      interval.regId.reset();
      if (!stackOnly.contains(name)) {
        unhandled.emplace_back(interval.startPoint(), name);
      }
    }
    std::ranges::sort(unhandled);

    auto expireOldIntervals = [&](int start) {
      // Prefer the register just released, subject to its other assignments.
      while (!assigned.empty() && assigned.begin()->first <= start) {
        auto expired = assigned.begin();
        auto reg = *intervals.at(expired->second).regId;
        auto pos = std::find(regOrder.begin(), regOrder.end(), reg);
        std::rotate(regOrder.begin(), pos, pos + 1);
        assigned.erase(expired);
      }
    };
    auto collectConflicts = [&](const LiveInterval &current) {
      conflicts.fill({});
      for (const auto &[end, name] : assigned) {
        const auto &other = intervals.at(name);
        if (!intersects(current, other))
          continue;
        auto &conflict = conflictFor(*other.regId);
        conflict.owner = &other;
        ++conflict.count;
      }
    };
    auto spillAtInterval = [&](LiveInterval &current) {
      int position = current.startPoint();
      auto priority = [&](const LiveInterval &interval) {
        double length = 0;
        for (const auto &range : interval.liveRanges)
          length += range.endPoint - range.startPoint;
        double accesses = 1.0 + interval.usePositions.size();
        return std::pair{length / (accesses * accesses * accesses),
                         std::pair{interval.nextUseAtOrAfter(position),
                                   interval.endPoint()}};
      };
      auto victim = assigned.end();
      auto worst = priority(current);
      for (auto it = assigned.begin(); it != assigned.end(); ++it) {
        const auto &other = intervals.at(it->second);
        const auto &conflict = conflictFor(*other.regId);
        // Evicting one value must resolve every conflict on this register.
        if (conflict.count != 1 || conflict.owner != &other)
          continue;
        if (auto score = priority(other); score > worst) {
          worst = score;
          victim = it;
        }
      }
      if (victim == assigned.end()) {
        return;
      }
      auto &previous = intervals.at(victim->second);
      current.regId = previous.regId;
      previous.regId.reset();
      assigned.erase(victim);
    };
    auto tryAllocateFreeReg = [&](LiveInterval &current) {
      auto bestCost = std::numeric_limits<std::size_t>::max();
      for (auto reg : regOrder) {
        if (conflictFor(reg).count)
          continue;
        const auto cost = current.saveCost[static_cast<std::size_t>(reg)];
        if (cost >= bestCost)
          continue;
        bestCost = cost;
        current.regId = reg;
        if (bestCost == 0)
          break;
      }
    };

    for (const auto &[start, name] : unhandled) {
      auto &current = intervals.at(name);
      expireOldIntervals(start);
      collectConflicts(current);
      tryAllocateFreeReg(current);
      if (!current.regId) {
        spillAtInterval(current);
      }

      if (current.regId) {
        assigned.emplace(current.endPoint(), name);
      }
    }
  }
};

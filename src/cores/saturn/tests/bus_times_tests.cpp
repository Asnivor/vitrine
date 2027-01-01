// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/saturn/bus_times.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

using vitrine::cores::saturn::BusTimes;

namespace {

// The same said as plainly as possible: the sixteen turns that came last, in order
struct Plain {
  struct Turn {
    std::int64_t from, to;
  };
  std::vector<Turn> turns;
  std::int64_t free = 0;

  void add(std::size_t at, Turn turn) {
    constexpr std::size_t kMost = 16;
    if (turns.size() == kMost) {
      if (at == 0) {
        return;
      }
      turns.erase(turns.begin());
      --at;
    }
    turns.insert(turns.begin() + static_cast<std::ptrdiff_t>(at), turn);
  }
  std::int64_t take(std::int64_t time, int clocks) {
    if (time < free) {
      for (std::size_t at = 0; at < turns.size(); ++at) {
        if (time + clocks <= turns[at].from) {
          add(at, {time, time + clocks});
          return time + clocks;
        }
        time = std::max(time, turns[at].to);
      }
      time = std::max(time, free);
    }
    if (time == free && !turns.empty()) {
      turns.back().to = time + clocks;
    } else {
      add(turns.size(), {time, time + clocks});
    }
    return free = time + clocks;
  }
};

} // namespace

TEST_CASE("Saturn's bus: one that is behind finds the gaps between the turns", "[saturn]") {
  BusTimes bus;
  CHECK(bus.take(100, 10) == 110);
  CHECK(bus.take(200, 10) == 210);
  CHECK(bus.take(120, 10) == 130); // between the two
  CHECK(bus.take(125, 80) == 290); // no gap is long enough
  CHECK(bus.take(205, 10) == 300);
}

TEST_CASE("Saturn's bus: the turns are those of a plain list", "[saturn]") {
  BusTimes bus;
  Plain plain;
  std::uint32_t random = 3;
  const auto next = [&random](std::uint32_t below) {
    random = random * 1664525U + 1013904223U;
    return static_cast<int>((random >> 8) % below);
  };
  std::int64_t time = 1000;
  for (int round = 0; round < 200'000; ++round) {
    time += next(24);
    const std::int64_t from = next(3) == 0 ? time - next(300) : time;
    const int clocks = 1 + next(20);
    REQUIRE(bus.take(from, clocks) == plain.take(from, clocks));
  }
}

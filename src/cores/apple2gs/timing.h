// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/apple2gs_cpu.h, apple2gs.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>

namespace vitrine::cores::apple2gs {

// Everything in the machine is timed in clocks of 14.31818 MHz (157.5 / 11), half the 28 MHz crystal.
inline constexpr std::uint64_t kMasterNumerator = 157'500'000;
inline constexpr std::uint64_t kMasterDenominator = 11;
inline constexpr double kMasterHz = static_cast<double>(kMasterNumerator) / static_cast<double>(kMasterDenominator);

// A scan line is 65 cycles of the Mega II (1.02 MHz): 64 of 14 clocks and a long one of 16.
inline constexpr std::uint32_t kLineClocks = 912;
inline constexpr int kLineCycles = 65;
inline constexpr int kLongCycle = 42; // the first after the 40 columns

// Lines and cycles count from the raster's own corner: the picture's first byte is at cycle kFirstColumn of line
// kTopBorder.
inline constexpr int kFirstColumn = 2;
inline constexpr int kColumns = 40;
inline constexpr int kTopBorder = 20;
inline constexpr int kLinesNtsc = 262;
inline constexpr int kLinesPal = 312;

constexpr std::uint32_t cycle_start(int cycle) {
  return static_cast<std::uint32_t>(cycle * 14 + (cycle > kLongCycle ? 2 : 0));
}
constexpr std::uint32_t cycle_length(int cycle) { return cycle == kLongCycle ? 16 : 14; }
constexpr int cycle_at(std::uint32_t offset) {
  if (offset < cycle_start(kLongCycle)) {
    return static_cast<int>(offset / 14);
  }
  return offset < cycle_start(kLongCycle + 1) ? kLongCycle : static_cast<int>((offset - 2) / 14);
}

// Whole microseconds, for the parts whose own times are given in them.
constexpr std::uint64_t to_microseconds(std::uint64_t clocks) { return clocks * 11 * 2 / 315; }
constexpr std::uint64_t from_microseconds(std::uint64_t us) { return (us * 315 + 21) / 22; }

// Where a time is in the raster: every line starts at a multiple of kLineClocks.
constexpr int cycle_of(std::uint64_t time) { return cycle_at(static_cast<std::uint32_t>(time % kLineClocks)); }

// The start of the first Mega II cycle at or after a time.
constexpr std::uint64_t next_cycle(std::uint64_t time, std::uint32_t& length) {
  const auto offset = static_cast<std::uint32_t>(time % kLineClocks);
  int cycle = cycle_at(offset);
  if (cycle_start(cycle) != offset) {
    ++cycle;
  }
  if (cycle == kLineCycles) {
    length = cycle_length(0);
    return time - offset + kLineClocks;
  }
  length = cycle_length(cycle);
  return time - offset + cycle_start(cycle);
}

// Q3, the 2 MHz clock of the disk port: it falls twice in every Mega II cycle.
constexpr std::uint32_t kQ3Falls[2] = {4, 11};

constexpr std::uint64_t q3_count(std::uint64_t time) {
  const auto offset = static_cast<std::uint32_t>(time % kLineClocks);
  const int cycle = cycle_at(offset);
  const std::uint32_t phase = offset - cycle_start(cycle);
  const std::uint64_t cycles = time / kLineClocks * kLineCycles + static_cast<std::uint64_t>(cycle);
  return cycles * 2 + (phase >= kQ3Falls[0] ? 1 : 0) + (phase >= kQ3Falls[1] ? 1 : 0);
}

// The time q3_count() first gives a count.
constexpr std::uint64_t q3_time(std::uint64_t count) {
  if (count == 0) {
    return 0;
  }
  const std::uint64_t cycle = (count - 1) / 2;
  return cycle / kLineCycles * kLineClocks + cycle_start(static_cast<int>(cycle % kLineCycles)) +
         kQ3Falls[(count - 1) & 1];
}

} // namespace vitrine::cores::apple2gs

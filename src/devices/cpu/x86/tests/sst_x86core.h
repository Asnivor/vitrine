// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/x86/core/x86_core.h"
#include "devices/cpu/x86/tests/moo_reader.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <set>
#include <string>
#include <utility>
#include <vector>

// The SingleStepTests suites of the 80286 and 80386 against X86Core: every register, every byte of memory. A recording
// starts with a jump to the instruction and goes on to the HLT after it, or to the HLT of the exception's handler. The
// clocks are not compared one by one, as the core counts them by the instruction; how close the totals come is
// measured.
namespace vitrine::x86_tests {

template <devices::X86Model kModel>
class SstX86Bench {
public:
  using Cpu = devices::X86Core<SstX86Bench, kModel>;
  static constexpr bool k32 = Cpu::k32;

  SstX86Bench() : cpu(*this), memory_(kMemory) {}

  // ---- the Link ----
  std::uint8_t read8(std::uint32_t address) { return memory_[address % kMemory]; }
  std::uint16_t read16(std::uint32_t address) {
    return static_cast<std::uint16_t>(read8(address) | (read8(address + 1) << 8));
  }
  std::uint32_t read32(std::uint32_t address) {
    return read16(address) | (static_cast<std::uint32_t>(read16(address + 2)) << 16);
  }
  void write8(std::uint32_t address, std::uint8_t value) {
    memory_[address % kMemory] = value;
    touched_.push_back(address % kMemory);
  }
  void write16(std::uint32_t address, std::uint16_t value) {
    write8(address, static_cast<std::uint8_t>(value));
    write8(address + 1, static_cast<std::uint8_t>(value >> 8));
  }
  void write32(std::uint32_t address, std::uint32_t value) {
    write16(address, static_cast<std::uint16_t>(value));
    write16(address + 2, static_cast<std::uint16_t>(value >> 16));
  }
  std::uint8_t in8(std::uint16_t) { return 0xFF; }
  std::uint16_t in16(std::uint16_t) { return 0xFFFF; }
  std::uint32_t in32(std::uint16_t) { return 0xFFFFFFFF; }
  void out8(std::uint16_t, std::uint8_t) {}
  void out16(std::uint16_t, std::uint16_t) {}
  void out32(std::uint16_t, std::uint32_t) {}
  std::uint8_t interrupt_acknowledge() { return 0xFF; }

  // Runs a test; what was wrong, or an empty string. `flags_mask` leaves out the flags that Intel calls undefined.
  std::string run(const MooTest& test, std::uint32_t flags_mask);

  Cpu cpu;
  std::int64_t clocks = 0; // that the last test took

private:
  static constexpr std::uint32_t kMemory = 1U << 24;
  std::vector<std::uint8_t> memory_;
  std::vector<std::uint32_t> touched_;
};

template <devices::X86Model kModel>
std::string SstX86Bench<kModel>::run(const MooTest& test, std::uint32_t flags_mask) {
  for (const std::uint32_t address : touched_) {
    memory_[address] = 0;
  }
  touched_.clear();
  for (const auto& [address, value] : test.initial.ram) {
    write8(address, value);
  }

  // Our numbers against the file's: the general registers in the CPU's order, the segments in ES CS SS DS FS GS order.
  constexpr std::array<int, 8> kGeneral =
      k32 ? std::array<int, 8>{kMooEax, kMooEcx, kMooEdx, kMooEbx, kMooEsp, kMooEbp, kMooEsi, kMooEdi}
          : std::array<int, 8>{kMooAx, kMooCx, kMooDx, kMooBx, kMooSp, kMooBp, kMooSi, kMooDi};
  constexpr std::array<int, 6> kSegments =
      k32 ? std::array<int, 6>{kMooEs32, kMooCs32, kMooSs32, kMooDs32, kMooFs32, kMooGs32}
          : std::array<int, 6>{kMooEs, kMooCs, kMooSs, kMooDs, -1, -1};
  constexpr int kIp = k32 ? static_cast<int>(kMooEip) : static_cast<int>(kMooIp);
  constexpr int kFlags = k32 ? static_cast<int>(kMooEflags) : static_cast<int>(kMooFlags);
  const auto& names = []() -> const auto& {
    if constexpr (k32) {
      return kMooNames32;
    } else {
      return kMooNames16;
    }
  }();
  const auto initial = [&](int index) { return test.initial.registers[static_cast<std::size_t>(index)]; };

  cpu.reset();
  for (std::size_t i = 0; i < 8; ++i) {
    cpu.regs[i] = initial(kGeneral[i]);
  }
  for (int i = 0; i < 6; ++i) {
    if (kSegments[static_cast<std::size_t>(i)] >= 0) {
      cpu.set_real_segment(i, static_cast<std::uint16_t>(initial(kSegments[static_cast<std::size_t>(i)])));
    }
  }
  if constexpr (k32) {
    cpu.set_control(initial(kMooCr0), initial(kMooCr3));
    cpu.set_debug_register(6, initial(kMooDr6));
    cpu.set_debug_register(7, initial(kMooDr7));
  }
  cpu.set_flags(initial(kFlags));
  cpu.set_ip(initial(kIp));

  const std::uint64_t start = cpu.cycles();
  for (int steps = 0; steps < 3000 && !cpu.halted(); ++steps) {
    cpu.step();
  }
  clocks = static_cast<std::int64_t>(cpu.cycles() - start);

  std::string problems;
  const auto report = [&problems](const std::string& text) {
    problems += problems.empty() ? "" : "; ";
    problems += text;
  };
  if (!cpu.halted()) {
    report("no HLT");
  }
  const auto check = [&](int index, std::uint32_t actual, std::uint32_t mask) {
    const std::uint32_t expected = test.final_register(index);
    // The files' own masks are about FLAGS, which has `flags_mask`.
    if (((actual ^ expected) & mask) != 0) {
      report(std::format("{} {:X}, not {:X}", names[static_cast<std::size_t>(index)], actual, expected));
    }
  };
  for (std::size_t i = 0; i < 8; ++i) {
    check(kGeneral[i], cpu.regs[i], 0xFFFFFFFF);
  }
  for (int i = 0; i < 6; ++i) {
    if (kSegments[static_cast<std::size_t>(i)] >= 0) {
      check(kSegments[static_cast<std::size_t>(i)], cpu.segment(i).selector, 0xFFFF);
    }
  }
  check(kIp, cpu.ip(), 0xFFFFFFFF);
  check(kFlags, cpu.flags(), flags_mask);
  if constexpr (k32) {
    check(kMooCr0, cpu.cr0(), 0xFFFFFFFF);
    check(kMooCr3, cpu.cr3(), 0xFFFFFFFF);
    check(kMooDr6, cpu.debug_register(6), 0xFFFFFFFF);
    check(kMooDr7, cpu.debug_register(7), 0xFFFFFFFF);
  }
  for (const auto& [address, value] : test.final.ram) {
    std::uint8_t mask = 0xFF;
    if (test.has_exception && address - test.exception_flags_address < 2) {
      mask = static_cast<std::uint8_t>(flags_mask >> ((address - test.exception_flags_address) * 8));
    }
    if (((memory_[address % kMemory] ^ value) & mask) != 0) {
      report(std::format("[{:06X}] {:02X}, not {:02X}", address, memory_[address % kMemory], value));
      break;
    }
  }
  return problems;
}

struct SstX86Totals {
  std::uint64_t passed = 0, failed = 0;
  std::uint64_t withdrawn = 0; // by the suite's author
  std::uint64_t excluded = 0;  // by us
  // The clocks from the jump to the HLT, ours against the chip's. A recording also has the jump's own end and the
  // HLT's, which are the same clocks in all of them: see kUncounted.
  struct Timing {
    const char* name;
    std::uint64_t tests = 0, clocks = 0, recorded = 0, within_two = 0;
  };
  std::array<Timing, 4> timing = {{{"instructions"}, {"faults"}, {"string"}, {"I/O"}}};
};

// Which of the four kinds of timing a file's test is.
inline std::size_t timing_kind(std::string name, bool fault) {
  while (name.size() > 2 && (name.starts_with("66") || name.starts_with("67"))) {
    name.erase(0, 2);
  }
  const auto opcode = name.size() == 2 ? std::strtol(name.c_str(), nullptr, 16) : 0;
  if ((opcode >= 0xE4 && opcode <= 0xE7) || (opcode >= 0xEC && opcode <= 0xEF) || (opcode >= 0x6C && opcode <= 0x6F)) {
    return 3;
  }
  if ((opcode >= 0xA4 && opcode <= 0xA7) || (opcode >= 0xAA && opcode <= 0xAF)) {
    return 2;
  }
  return fault ? 1 : 0;
}

// Runs the first `per_file` tests of each file, or all of them for 0. `flags_mask(file name)` is the FLAGS mask, and
// `excluded` has the hashes of the tests to leave out. With `timing`, prints how far each file's clocks are off;
// `first` then leaves out the tests before it, which the figures were taken from.
template <devices::X86Model kModel, class FlagsMask>
SstX86Totals run_x86_folder(const std::filesystem::path& folder, const std::filesystem::path& revocations,
                            std::uint32_t per_file, FlagsMask flags_mask, const std::set<std::string>& excluded,
                            bool timing = false, std::uint32_t first = 0) {
  constexpr std::size_t kLongestTest = 6000; // roughly, in bytes
  static SstX86Bench<kModel> bench;
  constexpr std::int64_t kUncounted = SstX86Bench<kModel>::k32 ? 4 : 6;
  const auto withdrawn = moo_revocations(revocations);
  SstX86Totals totals;
  for (const std::filesystem::path& path : moo_files(folder)) {
    MooFile file;
    INFO(path.string());
    REQUIRE(file.open(path, per_file * kLongestTest));
    std::string name = path.filename().string();
    name = name.substr(0, name.find(".MOO"));
    const std::uint32_t mask = flags_mask(name);
    std::uint64_t passed = 0, failed = 0;
    std::int64_t difference = 0;
    std::uint64_t absolute = 0;
    std::string first_problem;
    MooTest test;
    for (std::uint32_t i = 0; (per_file == 0 || i < per_file) && file.next(test); ++i) {
      if (i < first) {
        continue;
      }
      if (withdrawn.contains(test.hash)) {
        ++totals.withdrawn;
        continue;
      }
      if (excluded.contains(test.hash)) {
        ++totals.excluded;
        continue;
      }
      const std::string problem = bench.run(test, mask);
      if (problem.empty()) {
        ++passed;
        const auto recorded = static_cast<std::int64_t>(test.cycles.size());
        const std::int64_t error = bench.clocks + kUncounted - recorded;
        difference += error;
        absolute += static_cast<std::uint64_t>(std::abs(error));
        auto& kind = totals.timing[timing_kind(name, test.has_exception)];
        ++kind.tests;
        kind.clocks += static_cast<std::uint64_t>(bench.clocks + kUncounted);
        kind.recorded += static_cast<std::uint64_t>(recorded);
        kind.within_two += std::abs(error) <= 2 ? 1 : 0;
      } else {
        if (failed == 0) {
          first_problem =
              std::format("test {} ({}{}): {}", test.index, test.name,
                          test.has_exception ? std::format(", INT {}", test.exception) : std::string(), problem);
        }
        ++failed;
      }
    }
    totals.passed += passed;
    totals.failed += failed;
    if (failed != 0) {
      FAIL_CHECK(path.filename().string()
                 << ": " << failed << " of " << passed + failed << " wrong; " << first_problem);
    }
    if (timing && passed != 0) {
      const auto count = static_cast<double>(passed);
      WARN(std::format("{:10} clocks off by {:+.2f} on average, {:.2f} without the sign", name,
                       static_cast<double>(difference) / count, static_cast<double>(absolute) / count));
    }
  }
  if (timing) {
    for (const auto& kind : totals.timing) {
      WARN(std::format("{}: {} tests, {:.1f} % within two clocks; {} clocks, {} recorded", kind.name, kind.tests,
                       100.0 * static_cast<double>(kind.within_two) /
                           static_cast<double>(std::max<std::uint64_t>(kind.tests, 1)),
                       kind.clocks, kind.recorded));
    }
  }
  return totals;
}

} // namespace vitrine::x86_tests

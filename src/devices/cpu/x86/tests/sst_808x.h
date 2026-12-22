// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/x86/tests/moo_reader.h"
#include "devices/cpu/x86/x86_common.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <format>
#include <string>
#include <utility>
#include <vector>

// The SingleStepTests suites of the CPUs with the 8086's bus (8088, 8086, V20): every register, every byte of memory
// and every clock of the bus against the recording of a real chip. What is compared, and when a recording starts and
// ends, follows the suites' own notes (each suite's README) and XTCE-Blue's runner, by the suites' authors.
//
// The 8288's command lines, which the recordings hold too, are not compared: they follow from S2:S0 and the T-states,
// which are.
namespace vitrine::x86_tests {

namespace x86 = devices::x86;

// The recorded chip's surroundings: RAM and nothing else. Cpu is the CPU's template.
template <template <class> class Cpu, class Clock>
class Sst808xBench {
public:
  Sst808xBench() : cpu(*this), memory_(1 << 20) {}

  // ---- the Link ----
  void bus_start(x86::BusCycle, std::uint32_t, bool) {}
  bool ready() { return true; }
  std::uint16_t bus_read(x86::BusCycle kind, std::uint32_t address, bool word) {
    switch (kind) {
    case x86::BusCycle::kInterruptAcknowledge: return 0x20;
    case x86::BusCycle::kIoRead: return word ? 0xFFFF : 0xFF;
    case x86::BusCycle::kFetch:
      if (test_ != nullptr && streaming_) {
        const std::uint16_t low = stream_byte();
        return word ? static_cast<std::uint16_t>(low | (stream_byte() << 8)) : low;
      }
      break;
    default: break;
    }
    const std::uint16_t low = memory_[address];
    return word ? static_cast<std::uint16_t>(low | (memory_[(address + 1) & 0xFFFFF] << 8)) : low;
  }
  void bus_write(x86::BusCycle kind, std::uint32_t address, std::uint16_t value, bool word) {
    if (kind != x86::BusCycle::kMemoryWrite || ended_) {
      return;
    }
    poke(address, static_cast<std::uint8_t>(value));
    if (word) {
      poke((address + 1) & 0xFFFFF, static_cast<std::uint8_t>(value >> 8));
    }
  }
  void trace_clock(const Clock& clock) {
    const bool first = clock.queue_status == 1;
    if (!started_) {
      if (!(prefetched_ ? first : clock.ale)) {
        return;
      }
      started_ = true;
    }
    if (!ended_ && first && (streaming_ ? bytes_read_ >= test_->bytes.size() : first_bytes_left_ == 0)) {
      ended_ = true;
    }
    if (ended_) {
      return;
    }
    if (first) {
      --first_bytes_left_;
    }
    if (clock.queue_status == 1 || clock.queue_status == 3) {
      ++bytes_read_;
    }
    trace_.push_back(clock);
    if (!streaming_ && trace_.size() <= test_->cycles.size()) {
      const MooCycle& inputs = test_->cycles[trace_.size() - 1];
      cpu.set_intr(inputs.intr);
      cpu.set_nmi(inputs.nmi);
      cpu.set_busy(inputs.busy);
    }
  }
  void tick() {}

  // Runs a test; what was wrong, or an empty string.
  std::string run(const MooTest& test, bool streaming, bool nmi_at_entry, bool clocks = true);

  Cpu<Sst808xBench> cpu;

private:
  std::uint8_t stream_byte() {
    return stream_position_ < test_->bytes.size() ? test_->bytes[stream_position_++] : std::uint8_t{0x90};
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    memory_[address] = value;
    touched_.push_back(address);
  }
  [[nodiscard]] std::string compare_trace(const MooTest& test) const;

  std::vector<std::uint8_t> memory_;
  std::vector<std::uint32_t> touched_;
  const MooTest* test_ = nullptr;
  // MOO 1.0's tests end with the instruction, and its bytes come in order wherever they are fetched from; later ones
  // record the lines in and fetch from RAM.
  bool streaming_ = false;
  std::size_t stream_position_ = 0, bytes_read_ = 0;
  bool prefetched_ = false, started_ = false, ended_ = false;
  std::ptrdiff_t first_bytes_left_ = 0;
  std::vector<Clock> trace_;
};

template <template <class> class Cpu, class Clock>
std::string Sst808xBench<Cpu, Clock>::run(const MooTest& test, bool streaming, bool nmi_at_entry, bool clocks) {
  test_ = nullptr;
  for (const std::uint32_t address : touched_) {
    memory_[address] = 0;
  }
  touched_.clear();
  for (const auto& [address, value] : test.initial.ram) {
    poke(address & 0xFFFFF, value);
  }
  trace_.clear();
  streaming_ = streaming;
  prefetched_ = streaming || !test.initial.queue.empty();
  started_ = false;
  ended_ = false;
  bytes_read_ = 0;
  stream_position_ = std::min(test.initial.queue.size(), test.bytes.size());
  first_bytes_left_ = std::count_if(test.cycles.begin(), test.cycles.end(),
                                    [](const MooCycle& cycle) { return cycle.queue_status == 1; });

  using C = Cpu<Sst808xBench>;
  constexpr std::array<int, 8> kRegisters = {C::kAx, C::kBx, C::kCx, C::kDx, C::kSp, C::kBp, C::kSi, C::kDi};
  constexpr std::array<int, 8> kMooRegisters = {kMooAx, kMooBx, kMooCx, kMooDx, kMooSp, kMooBp, kMooSi, kMooDi};
  constexpr std::array<int, 4> kSegments = {C::kCs, C::kSs, C::kDs, C::kEs};
  constexpr std::array<int, 4> kMooSegments = {kMooCs, kMooSs, kMooDs, kMooEs};
  cpu.power_on();
  if (!test.cycles.empty()) {
    cpu.set_busy(test.cycles.front().busy);
    if (nmi_at_entry) {
      cpu.set_nmi(test.cycles.front().nmi);
    }
  }
  const auto initial = [&test](int index) {
    return static_cast<std::uint16_t>(test.initial.registers[static_cast<std::size_t>(index)]);
  };
  for (std::size_t i = 0; i < kRegisters.size(); ++i) {
    cpu.regs[static_cast<std::size_t>(kRegisters[i])] = initial(kMooRegisters[i]);
  }
  for (std::size_t i = 0; i < kSegments.size(); ++i) {
    cpu.segments[static_cast<std::size_t>(kSegments[i])] = initial(kMooSegments[i]);
  }
  cpu.set_flags(initial(kMooFlags));
  cpu.start_at(initial(kMooCs), initial(kMooIp), test.initial.queue);
  test_ = &test;

  // The registers belong to the boundary where the recording ends: the step after it is only run to complete the trace.
  auto regs = cpu.regs;
  auto segments = cpu.segments;
  std::uint16_t ip = 0;
  std::uint16_t flags = 0;
  const std::uint64_t limit = cpu.cycles() + test.cycles.size() + 400;
  while (!ended_ && cpu.cycles() < limit) {
    regs = cpu.regs;
    segments = cpu.segments;
    ip = cpu.ip();
    flags = cpu.flags();
    cpu.step();
  }

  std::string problems;
  const auto report = [&problems](const std::string& text) {
    problems += problems.empty() ? "" : "; ";
    problems += text;
  };
  if (!ended_) {
    report("the instruction never ended");
  }
  const auto check = [&](int index, std::uint16_t actual) {
    // The recordings hold the undefined flags as the chip left them, so a mask on FLAGS is not used.
    const std::uint32_t mask = index == kMooFlags ? 0xFFFF : test.final_mask(index);
    const std::uint32_t expected = test.final_register(index);
    if (((actual ^ expected) & mask & 0xFFFF) != 0) {
      report(std::format("{} {:04X}, not {:04X}", kMooNames16[static_cast<std::size_t>(index)], actual, expected));
    }
  };
  for (std::size_t i = 0; i < kRegisters.size(); ++i) {
    check(kMooRegisters[i], regs[static_cast<std::size_t>(kRegisters[i])]);
  }
  for (std::size_t i = 0; i < kSegments.size(); ++i) {
    check(kMooSegments[i], segments[static_cast<std::size_t>(kSegments[i])]);
  }
  check(kMooIp, ip);
  check(kMooFlags, flags);
  for (const auto& [address, value] : test.final.ram) {
    if (memory_[address & 0xFFFFF] != value) {
      report(std::format("[{:05X}] {:02X}, not {:02X}", address, memory_[address & 0xFFFFF], value));
      break;
    }
  }
  const std::string trace = clocks ? compare_trace(test) : std::string();
  if (!trace.empty()) {
    report(trace);
  }
  return problems;
}

template <template <class> class Cpu, class Clock>
std::string Sst808xBench<Cpu, Clock>::compare_trace(const MooTest& test) const {
  constexpr std::array<const char*, 6> kStates = {"Ti", "T1", "T2", "T3", "T4", "Tw"};
  constexpr auto kInta = static_cast<std::uint8_t>(x86::BusCycle::kInterruptAcknowledge);
  constexpr auto kHaltStatus = static_cast<std::uint8_t>(x86::BusCycle::kHalt);
  bool acknowledge = false;
  std::uint16_t data_mask = 0xFFFF;
  for (std::size_t i = 0; i < std::min(test.cycles.size(), trace_.size()); ++i) {
    const MooCycle& expected = test.cycles[i];
    const Clock& actual = trace_[i];
    const auto wrong = [i](const char* what, unsigned got, unsigned wanted) {
      return std::format("clock {}: {} {:X}, not {:X}", i, what, got, wanted);
    };
    if (static_cast<std::uint8_t>(actual.t_state) != expected.t_state) {
      return std::format("clock {}: {}, not {}", i, kStates[static_cast<std::size_t>(actual.t_state)],
                         kStates[expected.t_state % kStates.size()]);
    }
    if (actual.ale != expected.ale) {
      return wrong("ALE", actual.ale, expected.ale);
    }
    if (static_cast<std::uint8_t>(actual.status) != expected.status) {
      return wrong("status", static_cast<unsigned>(actual.status), expected.status);
    }
    if (actual.queue_status != expected.queue_status) {
      return wrong("queue status", actual.queue_status, expected.queue_status);
    }
    if ((expected.queue_status & 1) != 0 && actual.queue_byte != expected.queue_byte) {
      return wrong("queue byte", actual.queue_byte, expected.queue_byte);
    }
    if (!streaming_ && actual.lock == expected.lock) { // the recording has the pin, which is active low
      return wrong("LOCK#", actual.lock ? 0 : 1, expected.lock);
    }
    if (expected.ale) {
      acknowledge = expected.status == kInta;
      if (!acknowledge && expected.status != kHaltStatus && actual.address != expected.address) {
        return wrong("address", actual.address, expected.address);
      }
      if constexpr (Cpu<Sst808xBench>::kQueueSize == 6) {
        const bool high_lane = actual.word || (actual.address & 1) != 0;
        if (!acknowledge && expected.status != kHaltStatus && high_lane == expected.bhe) {
          return wrong("BHE#", high_lane ? 0 : 1, expected.bhe);
        }
        data_mask = (expected.address & 1) != 0 ? 0xFF00 : expected.bhe ? 0x00FF : 0xFFFF;
      } else {
        data_mask = 0x00FF;
      }
    }
    if (expected.t_state >= 2 && expected.segment < 4 && actual.segment != expected.segment) {
      return wrong("segment status", actual.segment, expected.segment);
    }
    const bool data_state = expected.t_state == 3 || expected.t_state == 5;
    if (data_state && (((expected.memory | expected.io) & 6) != 0 || acknowledge)) {
      if (!actual.data_valid) {
        return wrong("data valid", 0, 1);
      }
      const std::uint16_t mask = acknowledge ? std::uint16_t{0x00FF} : data_mask;
      const auto data = static_cast<std::uint16_t>(mask == 0xFF00 ? actual.data << 8 : actual.data);
      if (((data ^ expected.data) & mask) != 0) {
        return wrong("data", data & mask, expected.data & mask);
      }
    }
  }
  if (trace_.size() != test.cycles.size()) {
    return std::format("{} clocks, not {}", trace_.size(), test.cycles.size());
  }
  return {};
}

struct SstTotals {
  std::uint64_t passed = 0, failed = 0;
};

// Runs the first `per_file` tests of each file (0: all of them); the suites' tests are in no order. Every file that
// fails says so. Without `clocks`, only what the instruction did is compared, for a chip with another width of bus.
template <template <class> class Cpu, class Clock>
SstTotals run_808x_folder(const std::filesystem::path& folder, std::uint32_t per_file, bool nmi_at_entry = false,
                           bool clocks = true) {
  constexpr std::size_t kLongestTest = 6000; // roughly, in bytes
  static Sst808xBench<Cpu, Clock> bench;
  SstTotals totals;
  for (const std::filesystem::path& path : moo_files(folder)) {
    MooFile file;
    INFO(path.string());
    REQUIRE(file.open(path, per_file * kLongestTest));
    std::uint64_t passed = 0, failed = 0;
    std::string first_problem;
    MooTest test;
    for (std::uint32_t i = 0; (per_file == 0 || i < per_file) && file.next(test); ++i) {
      const std::string problem = bench.run(test, file.version() < 0x0102, nmi_at_entry, clocks);
      if (problem.empty()) {
        ++passed;
      } else {
        if (failed == 0) {
          first_problem = std::format("test {} ({}): {}", test.index, test.name, problem);
        }
        ++failed;
      }
    }
    totals.passed += passed;
    totals.failed += failed;
    if (failed != 0) {
      FAIL_CHECK(path.filename().string() << ": " << failed << " of " << passed + failed << " wrong; " << first_problem);
    }
  }
  return totals;
}

} // namespace vitrine::x86_tests

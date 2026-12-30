// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/smp/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/cpu/spc700/spc700.h"
#include "devices/sound/s_dsp/s_dsp.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// The Super Nintendo's sound unit: the S-SMP, which is an SPC700 with three timers, a boot program and four ports to
// the console in each direction, the S-DSP, and the 64K of memory that they share. It has a clock of its own.
//
// Time is in halves of the processor's usual cycle, about 2.05 million a second.
class SnesSound {
public:
  static constexpr std::size_t kPorts = 4;
  static constexpr std::size_t kBootSize = 64;
  static constexpr int kSampleTime = 2 * SDsp::kSteps;

  struct Sample {
    std::int64_t time;
    std::array<int, 2> level;
  };

  SnesSound();
  SnesSound(const SnesSound&) = delete; // the S-DSP knows where the memory is
  SnesSound& operator=(const SnesSound&) = delete;

  // Without Sony's boot program a small one of our own does the same.
  void set_boot_rom(std::span<const std::uint8_t> rom);
  void power_on();
  void reset();

  // Runs until just before that moment: what the console writes to a port then is there for what comes after.
  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t time() const { return now_; }
  // The samples since the last call.
  [[nodiscard]] std::vector<Sample>& samples() { return samples_; }

  [[nodiscard]] std::uint8_t read_port(std::size_t port) const { return to_console_[port % kPorts]; }
  void write_port(std::size_t port, std::uint8_t value) { from_console_[port % kPorts] = value; }

  [[nodiscard]] std::span<std::uint8_t, SDsp::kMemorySize> memory() { return ram_; }
  [[nodiscard]] const Spc700& cpu() const { return cpu_; }
  [[nodiscard]] const SDsp& dsp() const { return dsp_; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Timer {
    std::uint8_t clock = 0; // up to its period
    bool half = false;
    bool line = false;
    bool enabled = false;
    std::uint8_t target = 0;
    std::uint8_t count = 0;
    std::uint8_t output = 0;
  };
  static constexpr std::size_t kTimers = 3;

  [[nodiscard]] static bool is_port(std::uint16_t address) { return (address & 0xFFFC) == 0x00F4; }
  [[nodiscard]] std::size_t speed(const Spc700::Cycle& cycle) const;
  void access(const Spc700::Cycle& cycle);
  [[nodiscard]] std::uint8_t read(std::uint16_t address);
  [[nodiscard]] std::uint8_t read_register(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  void write_register(std::uint16_t address, std::uint8_t value);
  void write_control(std::uint8_t value);
  void run_timers(unsigned time);
  void move_timer(Timer& timer);

  std::array<std::uint8_t, SDsp::kMemorySize> ram_{};
  std::array<std::uint8_t, kBootSize> boot_{};
  Spc700 cpu_;
  SDsp dsp_;
  std::int64_t now_ = 0;
  std::int64_t dsp_now_ = 0;
  std::vector<Sample> samples_;

  std::array<std::uint8_t, kPorts> from_console_{};
  std::array<std::uint8_t, kPorts> to_console_{};
  std::array<Timer, kTimers> timers_{};
  std::array<std::uint8_t, 2> spare_{}; // two registers without a use
  std::uint8_t dsp_address_ = 0;
  std::uint8_t test_ = 0;
  bool boot_visible_ = true;
};

} // namespace vitrine::devices

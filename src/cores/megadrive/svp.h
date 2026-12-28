// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/md/cartridge/board/svp.cpp (the memory controller, the 68000's side), Copyright
// (c) 2004-2025 ares team, Near et al

#pragma once

#include "devices/cpu/ssp1601/ssp1601.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace vitrine::cores::megadrive {

// The Sega Virtua Processor in Virtua Racing's cartridge: an SSP1601 with 2K of its own for programs, 128K that the
// 68000 reads the finished picture from, and a controller that steps through both.
class Svp {
public:
  Svp();

  // The cartridge's words.
  void insert(std::span<const std::uint16_t> rom) { rom_ = rom; }
  void reset();
  // Up to a time in the 68000's clocks.
  void run_to(std::int64_t clock);

  // ---- the 68000's side, by byte addresses ----
  [[nodiscard]] std::uint16_t read(std::uint32_t address) const;
  // What the video processor copies comes one word late.
  [[nodiscard]] std::uint16_t read_copying(std::uint32_t address) { return std::exchange(copied_, read(address)); }
  void write(std::uint32_t address, std::uint16_t value, int lanes);
  [[nodiscard]] std::uint16_t read_register(std::uint32_t address, std::uint16_t open);
  void write_register(std::uint32_t address, std::uint16_t value);

  void sync_state(emu::StateArchive& archive);

private:
  friend class devices::Ssp1601<Svp>;
  static constexpr int kPointers = 6;
  static constexpr int kStatus = 3; // the register shared with the 68000

  // ---- the processor's ----
  std::uint16_t dsp_read(std::uint16_t address);
  std::uint16_t dsp_port_read(int port);
  void dsp_port_write(int port, std::uint16_t value);

  [[nodiscard]] bool programs(int port) const;
  std::uint16_t read_through(std::uint32_t& pointer);
  void write_through(std::uint32_t& pointer, std::uint16_t value);

  std::span<const std::uint16_t> rom_;
  std::vector<std::uint16_t> ram_;
  std::array<std::uint16_t, 0x400> program_{};
  std::array<std::uint16_t, 5> registers_{}; // PM0 to PM2, XST, PM4
  std::uint32_t control_ = 0;                // PMC
  std::array<std::uint32_t, kPointers> readers_{};
  std::array<std::uint32_t, kPointers> writers_{};
  bool has_address_ = false; // of the control register's two words, the first has been taken
  bool is_set_ = false;      // and here both: the next access gives them to a port
  std::uint16_t copied_ = 0; // the word before
  std::int64_t time_ = 0;    // of the processor, in its own clocks
  devices::Ssp1601<Svp> processor_{*this};
};

} // namespace vitrine::cores::megadrive

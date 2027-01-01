// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/disk_station.h"
#include "cores/shared/slot_bay.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::cores::m5 {

// The Brno modification: the board that Pavel Brychta, Jiri Kubin and Ladislav Novak made for the M5, on which it runs
// CP/M. A megabyte of memory in pages of 4K, any of which goes in each 4K of the processor's 64K; two ROMs in the
// cartridge's place, its own and BASIC-I; and a WD2797 with two drives of 80 tracks and two sides.
class BrnoBoard {
public:
  static constexpr std::size_t kPage = 0x1000;
  static constexpr std::size_t kRomSize = 0x2000;

  // Which of the board's parts answers in the cartridge's place.
  enum class Rom : std::uint8_t { Board, BasicI };

  explicit BrnoBoard(std::int64_t clock_hz);

  void power_on();
  void reset(std::int64_t now);

  // The memory page now in the processor's `page` (0 to 15).
  [[nodiscard]] std::uint8_t* memory(std::size_t page) { return memory_.data() + pages_[page] * kPage; }
  [[nodiscard]] std::vector<std::uint8_t>& all_memory() { return memory_; }
  // The monitor, the ROMs and the M5's own memory are out, and the board's memory is everywhere.
  [[nodiscard]] bool memory_only() const { return memory_only_; }
  // With the ROMs in, the board's memory may still be shut out.
  [[nodiscard]] bool memory_closed() const { return memory_closed_; }
  [[nodiscard]] Rom rom() const { return rom_; }

  // Ports &64 to &7C. `write` says whether the memory's layout changed.
  [[nodiscard]] std::uint8_t read(std::uint8_t port, std::int64_t now);
  bool write(std::uint16_t port, std::uint8_t value, std::int64_t now);

  // The drives' slots, numbered from 0, and what is known of the drives.
  [[nodiscard]] SlotBay& bay() { return bay_; }
  [[nodiscard]] const SlotBay& bay() const { return bay_; }
  [[nodiscard]] const DiskStation& disks() const { return disks_; }

  void catch_up(std::int64_t now) {
    serial_.run_to(now);
    static_cast<void>(serial_.take_sent());
    disks_.catch_up(now);
  }
  void sync_state(emu::StateArchive& archive);
  void ppi_port_a_output(int /*value*/) {}
  [[nodiscard]] int ppi_port_a_input() { return 0xFF; }
  void ppi_port_b_output(int /*value*/) {}
  [[nodiscard]] int ppi_port_b_input() { return 0xFF; }
  void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
  [[nodiscard]] int ppi_port_c_pins() { return 0xFF; }

private:
  void command(std::uint8_t value);
  std::vector<std::uint8_t> memory_;
  std::array<std::uint8_t, 16> pages_{};
  bool memory_only_ = false;
  bool memory_closed_ = false;
  Rom rom_ = Rom::Board;
  int drive_ = 0;
  int side_ = 0;
  bool motor_ = false;
  devices::I8251 serial_;
  devices::Ppi8255<BrnoBoard> ppi_{*this};
  DiskStation disks_;
  SlotBay bay_;
};

} // namespace vitrine::cores::m5

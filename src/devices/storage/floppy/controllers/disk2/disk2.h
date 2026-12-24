// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/formats/apple/apple_disk.h"

#include <array>
#include <span>

namespace vitrine::devices {

// The Disk II card. With the 341-0028 sequencer PROM loaded, the card runs that PROM's logic state
// sequencer on every 2.045 MHz tick and derives the read and write bits from the media's flux cells.
// Without it (or on the IIc, whose IWM is out of scope) the older bit-level approximation runs.
class Disk2 {
public:
  struct Drive {
    apple_disk::Image* image = nullptr;
    unsigned quarter_track = 0;
    unsigned phases = 0;
    std::uint32_t cell = 0, track_length = 0;
    std::uint64_t steps = 0, bumps = 0;
  };

  static constexpr unsigned kMostDrives = 4;

  // `drives` is two on Disk II's own card; the Apple III's controller has up to four.
  explicit Disk2(bool iwm = false, unsigned drives = 2) : drive_count_(drives), iwm_(iwm) {}
  void set_sequencer(std::span<const std::uint8_t, 256> prom);
  void tick(unsigned master_clocks, unsigned cpu_cycles = 1);
  void reset();
  void mount(unsigned drive, apple_disk::Image* image);
  // The drive in use, for a machine that chooses among more than two with lines of its own. Ports 10 and 11 choose the
  // first two.
  void select(unsigned drive) { selected_ = drive; }
  [[nodiscard]] std::uint8_t peek(unsigned port, std::uint8_t floating) const;
  std::uint8_t access(unsigned port, std::uint8_t floating, bool writing = false, std::uint8_t data = 0);
  [[nodiscard]] const Drive& drive(unsigned index) const { return drives_[index]; }
  [[nodiscard]] bool motor(unsigned drive) const { return drive == selected_ && (motor_ || spin_down_ != 0); }
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint32_t kRandomSeed = 0x9e3779b9u;

  [[nodiscard]] bool lss() const { return has_prom_ && !iwm_; }
  void phase(unsigned index, bool on);
  void bit_cell();
  void lss_clock(unsigned cpu_cycles);
  void lss_tick();
  void lss_cell();
  [[nodiscard]] std::uint32_t random();
  [[nodiscard]] bool protected_disk() const;

  [[nodiscard]] std::span<Drive> fitted() { return std::span(drives_).first(drive_count_); }

  unsigned drive_count_;
  std::array<Drive, kMostDrives> drives_{};
  unsigned selected_ = 0, clock_ = 0, spin_down_ = 0, hold_ = 0, write_bits_ = 0;
  bool motor_ = false, q6_ = false, q7_ = false;
  bool iwm_;
  std::uint8_t shift_ = 0, latch_ = 0, write_ = 0, mode_ = 0;
  // The sequencer PROM and its machine: the state, the data register, the CPU data bus (LOAD reads it),
  // the 7-master-clock tick remainder, the drive's pending read pulse, its run of zero cells, the
  // MC3470's weak-bit source and the level last presented to the write head.
  std::array<std::uint8_t, 256> prom_{};
  bool has_prom_ = false;
  std::uint8_t lss_state_ = 2, lss_data_ = 0, bus_ = 0;
  unsigned zero_run_ = 0;
  std::uint32_t random_ = kRandomSeed;
  bool pulse_ = false, write_level_ = false;
};

} // namespace vitrine::devices

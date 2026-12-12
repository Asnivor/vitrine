// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/formats/apple/apple_disk.h"

#include <array>

namespace vitrine::devices {

class Disk2 {
public:
  struct Drive {
    apple_disk::Image* image = nullptr;
    unsigned quarter_track = 0;
    unsigned phases = 0;
    std::uint32_t cell = 0, track_length = 0;
    std::uint64_t steps = 0, bumps = 0;
  };

  explicit Disk2(bool iwm = false) : iwm_(iwm) {}
  void tick(unsigned master_clocks, unsigned cpu_cycles = 1);
  void reset();
  void mount(unsigned drive, apple_disk::Image* image);
  [[nodiscard]] std::uint8_t peek(unsigned port, std::uint8_t floating) const;
  std::uint8_t access(unsigned port, std::uint8_t floating, bool writing = false, std::uint8_t data = 0);
  [[nodiscard]] const Drive& drive(unsigned index) const { return drives_[index]; }
  [[nodiscard]] bool motor(unsigned drive) const { return drive == selected_ && (motor_ || spin_down_ != 0); }
  void sync_state(emu::StateArchive& archive);

private:
  void phase(unsigned index, bool on);
  void bit_cell();
  [[nodiscard]] bool protected_disk() const;

  std::array<Drive, 2> drives_{};
  unsigned selected_ = 0, clock_ = 0, spin_down_ = 0, hold_ = 0, write_bits_ = 0;
  bool motor_ = false, q6_ = false, q7_ = false;
  bool iwm_;
  std::uint8_t shift_ = 0, latch_ = 0, write_ = 0, mode_ = 0;
};

} // namespace vitrine::devices

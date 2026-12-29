// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/flux_station.h"

#include <cstdint>

namespace vitrine::cores::nascom {

// Lucas's floppy disk controller for the NASBUS: an FD1793 at &E0 to &E3, the drive latch at &E4 and the signals to poll
// at &E5. It has two drives here, of the four that the latch can name: 80 tracks, both sides, double density.
class DiskController {
public:
  explicit DiskController(std::int64_t clock_hz);

  void attach(SlotBay& bay) { station_.attach(bay); }
  void reset(std::int64_t now);
  void catch_up(std::int64_t now) { station_.catch_up(now); }

  [[nodiscard]] static bool decodes(int port) { return port >= kFirstPort && port <= kStatusPort; }
  [[nodiscard]] std::uint8_t read(int port, std::int64_t now);
  void write(int port, std::uint8_t value, std::int64_t now);

  [[nodiscard]] FluxStation& station() { return station_; }
  [[nodiscard]] const FluxStation& station() const { return station_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kFirstPort = 0xE0, kSelectPort = 0xE4, kStatusPort = 0xE5;

  void turn_motors(std::int64_t now);

  FluxStation station_;
  const std::int64_t motor_time_; // how long a selection keeps the motors on
  std::uint8_t select_ = 0;
  std::int64_t motors_off_at_ = 0;
};

} // namespace vitrine::cores::nascom

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "cores/shared/upd765_station.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <string>

namespace vitrine::cores::pasopia {

// The PA7200 disk unit and its interface: a uPD765 with two double-sided drives of 35 tracks, polled by the ROMs at
// ports &E0 to &E6.
class DiskUnit final {
public:
  explicit DiskUnit(std::int64_t clock_hz);

  void attach(SlotBay& bay) { station_.attach(bay); }
  void reset(std::int64_t now);
  void catch_up(std::int64_t now) { station_.catch_up(now); }

  // `port` is &E0 to &E7, at the clock `now`.
  [[nodiscard]] std::uint8_t read(int port, std::int64_t now);
  void write(int port, std::uint8_t value, std::int64_t now);
  [[nodiscard]] bool busy() const { return station_.busy(); }
  // The drives and what is in them, for the frontend.
  [[nodiscard]] Upd765Station& station() { return station_; }

  void sync_state(emu::StateArchive& archive);

private:
  Upd765Station station_;
  bool in_reset_ = false; // port &E6 holds the controller's reset
};

// The drive light: the disks' while they work, else the tape's.
class DriveLights final : public emu::DriveLight {
public:
  DriveLights(const emu::DriveLight& tape, const DiskUnit& disks) : tape_(tape), disks_(disks) {}
  [[nodiscard]] bool light_on() const override { return disks_.busy() || tape_.light_on(); }
  [[nodiscard]] std::string light_label() const override { return disks_.busy() ? "Disk" : tape_.light_label(); }

private:
  const emu::DriveLight& tape_;
  const DiskUnit& disks_;
};

} // namespace vitrine::cores::pasopia

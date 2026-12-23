// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/flux_station.h"
#include "cores/shared/slot_bay.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/services.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores {

// A uPD765 with two drives and their slots: FluxStation's counterpart for machines with NEC's controller. The machine
// decodes the chip's two registers and its own latches, sets the chip's wiring once, turns the motors, and calls
// catch_up() before it touches any of them.
class Upd765Station final : public emu::DriveActivity, public emu::DiskInfo, public emu::DriveLight {
public:
  static constexpr int kDrives = 2;

  // `sound` names the drives' noises (emu::DriveActivity).
  explicit Upd765Station(FluxStationSetup setup, std::string sound = "5.25inch");

  void attach(SlotBay& bay);
  void reset(std::int64_t now);
  void catch_up(std::int64_t now);

  [[nodiscard]] devices::Upd765& controller() { return controller_; }
  [[nodiscard]] devices::FloppyDrive& drive(int index) { return drives_[static_cast<std::size_t>(index)]; }
  void motors(bool on);

  void sync_state(emu::StateArchive& archive);

  // ---- emu::DriveActivity, emu::DiskInfo and emu::DriveLight ----
  [[nodiscard]] std::vector<Drive> drives() const override;
  [[nodiscard]] int disk_drives() const override { return kDrives; }
  [[nodiscard]] Live disk_live(int drive) const override;
  [[nodiscard]] std::optional<Report> disk_report(int drive) const override;
  [[nodiscard]] std::string drive_slot_id(int drive) const override { return slot_id(drive); }
  [[nodiscard]] bool light_on() const override { return controller_.active(); }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }

private:
  struct CachedReport {
    const devices::FluxDisk* disk = nullptr;
    std::uint64_t changes = 0;
    std::optional<Report> report;
  };

  static std::string slot_id(int drive) { return "disk" + std::to_string(drive + 1); }

  const FluxStationSetup setup_;
  const std::string sound_;
  devices::Upd765 controller_;
  std::array<devices::FloppyDrive, kDrives> drives_;
  std::array<FluxSlot, kDrives> slots_;
  std::int64_t caught_up_ = 0;
  mutable std::array<CachedReport, kDrives> reports_;
};

} // namespace vitrine::cores

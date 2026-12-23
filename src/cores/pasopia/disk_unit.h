// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/disk_station.h"
#include "cores/shared/slot_bay.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores::pasopia {

// The PA7200 disk unit and its interface: a uPD765 with two double-sided drives of 35 tracks, polled by the ROMs at
// ports &E0 to &E6.
class DiskUnit final : public emu::DriveActivity, public emu::DiskInfo {
public:
  static constexpr std::size_t kDrives = 2;

  explicit DiskUnit(std::int64_t clock_hz);

  void attach(SlotBay& bay);
  void reset(std::int64_t now);
  void catch_up(std::int64_t now);

  // `port` is &E0 to &E7, at the clock `now`.
  [[nodiscard]] std::uint8_t read(int port, std::int64_t now);
  void write(int port, std::uint8_t value, std::int64_t now);
  [[nodiscard]] bool busy() const { return controller_.active(); }

  void sync_state(emu::StateArchive& archive);

  // ---- emu::DriveActivity and emu::DiskInfo ----
  [[nodiscard]] std::vector<Drive> drives() const override;
  [[nodiscard]] int disk_drives() const override { return static_cast<int>(kDrives); }
  [[nodiscard]] Live disk_live(int drive) const override;
  [[nodiscard]] std::optional<Report> disk_report(int drive) const override;
  [[nodiscard]] std::string drive_slot_id(int drive) const override { return slot_id(static_cast<std::size_t>(drive)); }

private:
  struct CachedReport {
    const devices::FluxDisk* disk = nullptr;
    std::uint64_t changes = 0;
    std::optional<Report> report;
  };

  static std::string slot_id(std::size_t drive) { return "disk" + std::to_string(drive + 1); }

  devices::Upd765 controller_;
  std::array<devices::FloppyDrive, kDrives> drives_;
  std::array<DiskSlot, kDrives> slots_;
  std::int64_t caught_up_ = 0;
  bool in_reset_ = false; // port &E6 holds the controller's reset
  mutable std::array<CachedReport, kDrives> reports_;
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

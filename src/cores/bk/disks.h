// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/disk_station.h"
#include "cores/shared/slot_bay.h"
#include "devices/storage/floppy/controllers/k1801vp128/k1801vp128.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores::bk {

// The disk controller's board: an 1801VP1-128 with two drives, their slots and what the frontend shows of them.
class Disks final : public emu::DriveActivity, public emu::DiskInfo, public emu::DriveLight {
public:
  static constexpr std::size_t kDrives = devices::K1801Vp128::kDrives;

  explicit Disks(std::int64_t clock_hz);

  void attach(SlotBay& bay);
  [[nodiscard]] devices::K1801Vp128& controller() { return controller_; }
  void sync_state(emu::StateArchive& archive);

  // ---- emu::DriveActivity, emu::DiskInfo and emu::DriveLight ----
  [[nodiscard]] std::vector<Drive> drives() const override;
  [[nodiscard]] int disk_drives() const override { return static_cast<int>(kDrives); }
  [[nodiscard]] Live disk_live(int drive) const override;
  [[nodiscard]] std::optional<Report> disk_report(int drive) const override;
  [[nodiscard]] std::string drive_slot_id(int drive) const override { return slot_id(static_cast<std::size_t>(drive)); }
  [[nodiscard]] bool light_on() const override { return controller_.motor_on(); }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }

private:
  struct CachedReport {
    const devices::FluxDisk* disk = nullptr;
    std::uint64_t changes = 0;
    std::optional<Report> report;
  };

  static std::string slot_id(std::size_t drive) { return "disk" + std::to_string(drive + 1); }

  devices::K1801Vp128 controller_;
  std::array<devices::FloppyDrive, kDrives> drives_;
  std::array<DiskSlot, kDrives> slots_;
  mutable std::array<CachedReport, kDrives> reports_;
};

} // namespace vitrine::cores::bk

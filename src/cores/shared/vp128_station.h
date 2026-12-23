// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/disk_station.h"
#include "cores/shared/slot_bay.h"
#include "devices/storage/floppy/controllers/k1801vp128/k1801vp128.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

// An 1801VP1-128 with its drives (two on the BK, four on the UKNC), their slots and what the frontend shows of them.
class Vp128Station final : public emu::DriveActivity, public emu::DiskInfo, public emu::DriveLight {
public:
  // `extensions[0]` names the raw format. `state_name` is the section's in a state.
  Vp128Station(std::string state_name, devices::K1801Vp128::Wiring wiring, std::vector<std::string> labels,
               const std::vector<std::string>& extensions, std::int64_t clock_hz);

  void attach(SlotBay& bay);
  [[nodiscard]] devices::K1801Vp128& controller() { return controller_; }
  void sync_state(emu::StateArchive& archive);

  // ---- emu::DriveActivity, emu::DiskInfo and emu::DriveLight ----
  [[nodiscard]] std::vector<Drive> drives() const override;
  [[nodiscard]] int disk_drives() const override { return static_cast<int>(units_.size()); }
  [[nodiscard]] Live disk_live(int drive) const override;
  [[nodiscard]] std::optional<Report> disk_report(int drive) const override;
  [[nodiscard]] std::string drive_slot_id(int drive) const override { return slot_id(static_cast<std::size_t>(drive)); }
  [[nodiscard]] bool light_on() const override { return controller_.motor_on(); }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }

private:
  struct Unit {
    Unit(emu::MediaSlot media, const devices::DiskGeometry& geometry)
        : drive(devices::FloppyDriveProfile::kFloppy525), slot(std::move(media), geometry, drive) {}

    devices::FloppyDrive drive;
    DiskSlot slot;
    // the last report made, and of what
    const devices::FluxDisk* reported_disk = nullptr;
    std::uint64_t reported_changes = 0;
    std::optional<Report> report;
  };

  static std::string slot_id(std::size_t drive) { return "disk" + std::to_string(drive + 1); }

  std::string state_name_;
  devices::K1801Vp128 controller_;
  std::vector<std::unique_ptr<Unit>> units_;
};

} // namespace vitrine::cores

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/disk_station.h"
#include "cores/shared/slot_bay.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores {

// A uPD765 with two drives, their slots, and what the frontend shows of them. The machine decodes the controller's
// registers and its own latches, and calls catch_up() before touching either.
class Upd765Station final : public emu::DriveActivity, public emu::DiskInfo {
public:
  static constexpr std::size_t kDrives = 2;

  struct Setup {
    devices::DiskGeometry geometry; // of an image that is the sectors alone
    std::vector<std::string> extensions; // the first is that image's
    devices::FloppyDriveProfile drive;
    int step_ms = 6; // for the drives' sound
  };

  Upd765Station(Setup setup, std::int64_t clock_hz);

  void attach(SlotBay& bay);
  // The computer's reset: the controller's too, and the motors stop.
  void reset(std::int64_t now);
  void catch_up(std::int64_t now);

  [[nodiscard]] devices::Upd765& controller() { return controller_; }
  // The motors turn together.
  void set_motors(bool on);
  [[nodiscard]] bool busy() const { return controller_.active(); }

  // For inside the machine's own section.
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
  int step_ms_;
  std::int64_t caught_up_ = 0;
  mutable std::array<CachedReport, kDrives> reports_;
};

} // namespace vitrine::cores

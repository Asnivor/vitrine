// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "devices/storage/floppy/controllers/wd1793/wd1793.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/services.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores {

// One floppy drive's slot: its disks, the one in, and each written disk back as an image of the machine's own raw
// format (its sectors one after another, cylinder by cylinder with the sides together).
// The drives of a DiskStation: 80 tracks and 5.25 inches unless the machine says otherwise.
struct DiskMechanism {
  const devices::FloppyDriveProfile& profile = devices::FloppyDriveProfile::kFloppy525;
  const char* kind = "5.25inch"; // which drive's sounds it makes
  // Disks of 40 tracks are read two steps to a track, as their makers' own loaders did in a drive of 80 (the SMC-777).
  bool two_steps_for_40_tracks = false;
};

class DiskSlot final : public QueuedSlot<std::shared_ptr<devices::FluxDisk>> {
public:
  // `extensions[0]` names the format a changed disk is saved in: D88, or the raw one, which has no header and whose
  // geometry says what is in it.
  DiskSlot(emu::MediaSlot slot, devices::DiskGeometry geometry, devices::FloppyDrive& drive,
           bool two_steps_for_40_tracks)
      : QueuedSlot(std::move(slot)), geometry_(geometry), drive_(drive),
        two_steps_for_40_tracks_(two_steps_for_40_tracks) {}

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override;
  [[nodiscard]] std::optional<bool> write_protected() const override;
  bool set_write_protected(bool on) override;

  [[nodiscard]] std::string current_name() const;
  void sync_state(emu::StateArchive& archive);

private:
  void changed(bool restored) override;

  devices::DiskGeometry geometry_;
  devices::FloppyDrive& drive_;
  const bool two_steps_for_40_tracks_;
};

// A WD1793 with two drives, their slots, and what the frontend shows of them. The machine decodes the controller's
// registers and its own drive, side and motor latches; it calls catch_up() before touching either.
class DiskStation final : public emu::DriveActivity, public emu::DiskInfo {
public:
  static constexpr std::size_t kDrives = 2;

  DiskStation(devices::DiskGeometry geometry, std::vector<std::string> extensions, std::int64_t clock_hz,
              DiskMechanism mechanism = {});

  void attach(SlotBay& bay);
  void reset(std::int64_t now);
  void catch_up(std::int64_t now);

  [[nodiscard]] devices::Wd1793& controller() { return controller_; }
  // The latches: the drive selected and its side. The motors turn together.
  void select(int drive, int side, bool double_density, bool motor);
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

  const DiskMechanism mechanism_;
  devices::Wd1793 controller_;
  std::array<devices::FloppyDrive, kDrives> drives_;
  std::array<DiskSlot, kDrives> slots_;
  std::int64_t caught_up_ = 0;
  mutable std::array<CachedReport, kDrives> reports_;
};

// The drive light of a machine with a cassette recorder and disks: the disks' while they work, else the tape's.
class TapeAndDiskLight final : public emu::DriveLight {
public:
  TapeAndDiskLight(const emu::DriveLight& tape, const DiskStation& disks) : tape_(tape), disks_(disks) {}
  [[nodiscard]] bool light_on() const override { return disks_.busy() || tape_.light_on(); }
  [[nodiscard]] std::string light_label() const override { return disks_.busy() ? "Disk" : tape_.light_label(); }

private:
  const emu::DriveLight& tape_;
  const DiskStation& disks_;
};

} // namespace vitrine::cores

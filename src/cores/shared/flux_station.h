// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/services.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {

// What a FluxStation is told of its machine.
struct FluxStationSetup {
  using Load = std::function<devices::FluxDisk(std::span<const std::uint8_t> image, std::string_view name)>;
  using Check = std::function<void(const devices::FluxDisk& disk)>;
  using Save =
      std::function<std::optional<emu::MediaBay::Written>(const devices::FluxDisk& disk, std::string_view name)>;
  using Profile = std::function<devices::FloppyDriveProfile(const devices::FluxDisk* disk)>;

  std::int64_t clock_hz = 0;
  std::vector<std::string> extensions; // besides the flux images', which every machine takes
  Load load;               // throws devices::DiskFormatError for an image it can't read; not asked about flux images
  std::string written_as;  // the format a written disk is saved in (devices::write_disk_image)
  Profile profile;         // the drive for a disk, or for none: a machine may take disks of two sizes
  Check check = {};        // throws devices::DiskFormatError for a flux image of a disk that the drives can't take
  Save save = {};          // how a written disk is saved, where `written_as` isn't enough: a machine with several formats
  int drives = 2;          // up to four
};

// One floppy drive's slot in a FluxStation.
class FluxSlot final : public QueuedSlot<std::shared_ptr<devices::FluxDisk>> {
public:
  FluxSlot(emu::MediaSlot slot, const FluxStationSetup& setup, devices::FloppyDrive& drive)
      : QueuedSlot(std::move(slot)), setup_(setup), drive_(drive) {}

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override;
  [[nodiscard]] std::optional<std::vector<std::uint8_t>>
  merge_files(std::span<const emu::NamedFile> files) const override;
  [[nodiscard]] std::optional<bool> write_protected() const override;
  bool set_write_protected(bool on) override;

  [[nodiscard]] std::string current_name() const;
  void sync_state(emu::StateArchive& archive);

private:
  void changed(bool restored) override;

  const FluxStationSetup& setup_;
  devices::FloppyDrive& drive_;
};

// A WD177x or WD179x that follows the disk's cells, FM and MFM, with its drives, two unless the machine has more, and their slots. DiskStation is the
// same round a WD1793 for MFM disks of one format; this one is for machines whose disks mix densities or sizes. The
// machine sets the chip's kind, decodes its registers and its own latches, turns the motors, and calls catch_up()
// before it touches any of them.
class FluxStation final : public emu::DriveActivity, public emu::DiskInfo, public emu::DriveLight {
public:
  static constexpr int kDrives = 2; // of most machines

  explicit FluxStation(FluxStationSetup setup);

  void attach(SlotBay& bay);
  void catch_up(std::int64_t now);

  [[nodiscard]] devices::Wd1772& controller() { return controller_; }
  [[nodiscard]] const devices::Wd1772& controller() const { return controller_; }
  [[nodiscard]] devices::FloppyDrive& drive(int index) { return drives_[static_cast<std::size_t>(index)]; }
  // The disk in a drive, or null.
  [[nodiscard]] const devices::FluxDisk* disk(int index) const {
    return drives_[static_cast<std::size_t>(index)].disk.get();
  }

  void sync_state(emu::StateArchive& archive);

  // ---- emu::DriveActivity, emu::DiskInfo and emu::DriveLight ----
  [[nodiscard]] std::vector<Drive> drives() const override;
  [[nodiscard]] int disk_drives() const override { return static_cast<int>(drives_.size()); }
  [[nodiscard]] Live disk_live(int drive) const override;
  [[nodiscard]] std::optional<Report> disk_report(int drive) const override;
  [[nodiscard]] std::string drive_slot_id(int drive) const override { return slot_id(drive); }
  [[nodiscard]] bool light_on() const override { return controller_.busy(); }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }

private:
  struct CachedReport {
    const devices::FluxDisk* disk = nullptr;
    std::uint64_t changes = 0;
    std::optional<Report> report;
  };

  static std::string slot_id(int drive) { return "disk" + std::to_string(drive + 1); }

  const FluxStationSetup setup_;
  devices::Wd1772 controller_;
  std::deque<devices::FloppyDrive> drives_; // (deques: they stay where they are made)
  std::deque<FluxSlot> slots_;
  std::int64_t caught_up_ = 0;
  mutable std::vector<CachedReport> reports_;
};

} // namespace vitrine::cores

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/formats/pc/pc_formats.h"
#include "devices/storage/hard_disk/disk_image.h"
#include "emu/services.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores {

// A floppy drive of a machine whose disks a PC's tools write: its slot takes every image that a PC's drive does
// (devices/storage/floppy/formats/pc). What was written comes back in the image's own format, or as an HFE.
// The controller is the machine's, and so is the motor.
class PcDriveSlot final : public QueuedSlot<std::shared_ptr<devices::PcDisk>> {
public:
  // `kind`: the mechanism, for the drive's sounds ("3.5inch", "5.25inch"). `clock_hz`: what now() counts.
  PcDriveSlot(emu::MediaSlot slot, const devices::FloppyDriveProfile& profile, std::string kind, int clock_hz);

  // A plain image of just this many bytes is of this disk, whatever a PC would make of it.
  void set_own_disk(const devices::DiskGeometry& geometry) { own_disk_ = geometry; }
  void set_own_disks(std::span<const devices::DiskGeometry> geometries) {
    own_disks_.assign(geometries.begin(), geometries.end());
  }

  // The files such a slot takes.
  [[nodiscard]] static std::vector<std::string> extensions();

  [[nodiscard]] devices::FloppyDrive& drive() { return drive_; }
  [[nodiscard]] const devices::FloppyDrive& drive() const { return drive_; }
  [[nodiscard]] const std::string& kind() const { return kind_; }
  [[nodiscard]] std::string current_name() const;

  // Time passes only for a hand that changes the disk; the controller clocks the drive.
  void run_to(std::int64_t now);
  [[nodiscard]] std::int64_t next_event() const { return arrival_; }

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override;
  [[nodiscard]] std::optional<std::vector<std::uint8_t>>
  merge_files(std::span<const emu::NamedFile> files) const override;
  [[nodiscard]] std::optional<bool> write_protected() const override;
  bool set_write_protected(bool on) override;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

  void changed(bool restored) override;
  void load();

  devices::FloppyDrive drive_;
  std::string kind_;
  int clock_hz_;
  std::optional<devices::DiskGeometry> own_disk_;
  std::vector<devices::DiskGeometry> own_disks_;
  std::int64_t now_ = 0;
  std::int64_t arrival_ = kNever; // when a disk put in place of another is in
};

// A hard disk's slot: a plain image or a CHD, 512 bytes a sector.
class HardDiskSlot final : public QueuedSlot<std::shared_ptr<devices::DiskImage>> {
public:
  explicit HardDiskSlot(emu::MediaSlot slot) : QueuedSlot(std::move(slot)) {}

  [[nodiscard]] static std::vector<std::string> extensions();
  // The disk now in, or null.
  [[nodiscard]] devices::DiskImage* disk() const;

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override;

  void sync_state(emu::StateArchive& archive);

private:
  void changed(bool /*restored*/) override {}
};

// What the frontend shows of a machine's PC drives.
class PcDriveReports final : public emu::DriveActivity, public emu::DiskInfo, public emu::DriveLight {
public:
  void attach(const PcDriveSlot& slot);
  // For a light that a hard disk shares.
  void set_hard_disk_busy(bool busy) { hard_disk_busy_ = busy; }

  [[nodiscard]] std::vector<Drive> drives() const override;
  [[nodiscard]] int disk_drives() const override { return static_cast<int>(slots_.size()); }
  [[nodiscard]] Live disk_live(int drive) const override;
  [[nodiscard]] std::optional<Report> disk_report(int drive) const override;
  [[nodiscard]] std::string drive_slot_id(int drive) const override {
    return slots_[static_cast<std::size_t>(drive)]->slot().id;
  }
  [[nodiscard]] bool light_on() const override;
  [[nodiscard]] std::string light_label() const override { return "Disk"; }

private:
  struct Reported {
    const devices::FluxDisk* disk = nullptr;
    std::uint64_t changes = 0;
    std::optional<Report> report;
  };

  std::vector<const PcDriveSlot*> slots_;
  bool hard_disk_busy_ = false;
  mutable std::vector<Reported> reported_;
};

} // namespace vitrine::cores

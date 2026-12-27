// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores::apf {

// One drive's slot: its disks, and each written one back as an image.
class DiskSlot final : public QueuedSlot<std::shared_ptr<devices::FluxDisk>> {
public:
  DiskSlot(emu::MediaSlot slot, devices::FloppyDrive& drive) : QueuedSlot(std::move(slot)), drive_(drive) {}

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

  devices::FloppyDrive& drive_;
};

// The Imagination Machine's disk interface: an FD1771, whose data bus is inverted, with two drives, and a latch that
// picks one and turns the motors. Every call has the machine's clock.
class DiskInterface final : public emu::DriveActivity, public emu::DiskInfo {
public:
  static constexpr std::size_t kDrives = 2;

  explicit DiskInterface(std::int64_t clock_hz);
  DiskInterface(const DiskInterface&) = delete;
  DiskInterface& operator=(const DiskInterface&) = delete;

  void attach(SlotBay& bay);
  void reset(std::int64_t now);
  void catch_up(std::int64_t now);

  // The chip's registers, at 6500h.
  [[nodiscard]] std::uint8_t read(int address, std::int64_t now);
  void write(int address, std::uint8_t value, std::int64_t now);
  [[nodiscard]] std::uint8_t peek(int address) const { return controller_.peek(address & 3); }
  // The latch, at 6600h.
  void select(std::uint8_t value, std::int64_t now);

  [[nodiscard]] bool busy() const { return controller_.busy(); }
  void sync_state(emu::StateArchive& archive);

  // ---- emu::DriveActivity and emu::DiskInfo ----
  [[nodiscard]] std::vector<Drive> drives() const override;
  [[nodiscard]] int disk_drives() const override { return static_cast<int>(kDrives); }
  [[nodiscard]] Live disk_live(int drive) const override;
  [[nodiscard]] std::optional<Report> disk_report(int drive) const override;
  [[nodiscard]] std::string drive_slot_id(int drive) const override;

private:
  devices::Wd1772 controller_;
  std::array<devices::FloppyDrive, kDrives> drives_;
  std::array<DiskSlot, kDrives> slots_;
  std::int64_t caught_up_ = 0;
};

// The drive light: the disks' while they work, else the tape's.
class TapeAndDiskLight final : public emu::DriveLight {
public:
  TapeAndDiskLight(const emu::DriveLight& tape, const DiskInterface& disks) : tape_(tape), disks_(disks) {}
  [[nodiscard]] bool light_on() const override { return disks_.busy() || tape_.light_on(); }
  [[nodiscard]] std::string light_label() const override { return disks_.busy() ? "Disk" : tape_.light_label(); }

private:
  const emu::DriveLight& tape_;
  const DiskInterface& disks_;
};

} // namespace vitrine::cores::apf

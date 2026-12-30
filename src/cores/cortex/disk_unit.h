// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "devices/storage/floppy/controllers/tms9909/tms9909.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::cortex {

// One of the Cortex's drives' slots.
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

// The Cortex's disk interface: a TMS9909 and two 5.25-inch drives of 80 tracks and two sides. A drive's motor starts
// when the controller selects it and runs for five seconds after; for its first second the drive isn't ready.
class DiskUnit final : public emu::DriveActivity, public emu::DiskInfo, public emu::DriveLight {
public:
  static constexpr int kDrives = 2;

  DiskUnit(devices::Tms9909::Dma& dma, int clock_hz);

  void attach(SlotBay& bay);
  void reset();
  void catch_up(std::int64_t now);
  [[nodiscard]] devices::Tms9909& controller() { return controller_; }

  void sync_state(emu::StateArchive& archive);

  // ---- emu::DriveActivity, emu::DiskInfo and emu::DriveLight ----
  [[nodiscard]] std::vector<Drive> drives() const override;
  [[nodiscard]] int disk_drives() const override { return kDrives; }
  [[nodiscard]] Live disk_live(int drive) const override;
  [[nodiscard]] std::optional<Report> disk_report(int drive) const override;
  [[nodiscard]] std::string drive_slot_id(int drive) const override { return "disk" + std::to_string(drive); }
  [[nodiscard]] bool light_on() const override { return controller_.busy(); }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }

private:
  // What is known of a drive's disk, until it changes.
  struct CachedReport {
    const devices::FluxDisk* disk = nullptr;
    std::uint64_t changes = 0;
    std::optional<Report> report;
  };

  void set_motor(bool on);

  int clock_hz_;
  devices::Tms9909 controller_;
  std::array<devices::FloppyDrive, kDrives> drives_;
  std::array<DiskSlot, kDrives> slots_;
  std::int64_t caught_up_ = 0;
  bool motor_ = false;
  std::int64_t running_ = 0; // since the motor started
  std::int64_t unused_ = 0;  // since a drive was selected
  mutable std::array<CachedReport, kDrives> reports_;
};

} // namespace vitrine::cores::cortex

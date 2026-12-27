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
#include <vector>

namespace vitrine::cores {

// The disks of one drive: raw .img files and any other disk image, written back as .img.
class ComxDiskSlot final : public QueuedSlot<std::shared_ptr<devices::FluxDisk>> {
public:
  ComxDiskSlot(emu::MediaSlot slot, devices::FloppyDrive& drive) : QueuedSlot(std::move(slot)), drive_(drive) {}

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

// The COMX-35's floppy card: a WD1770 and two single-density drives, on one port of the CPU.
//
//   OUT 2, Q high   the latch: bits 0-1 the chip's register, 2 drive 1, 3 drive 2, 4 DRQ on EF4, 5 the side
//   OUT 2, Q low    that register
//   INP 2, Q high   bit 0: INTRQ
//   INP 2, Q low    that register
//   EF4             pulled low while DRQ is off, with the latch's bit 4 set
//
// Source: MAME's src/devices/bus/comx35/fdc.cpp (BSD-3-Clause, Curt Coder), as behaviour, and COMX DOS itself.
class ComxDiskCard final : public emu::DriveActivity, public emu::DiskInfo {
public:
  static constexpr std::size_t kDrives = 2;

  explicit ComxDiskCard(std::int64_t clock_hz);

  void attach(SlotBay& bay);
  void reset(std::int64_t now);

  [[nodiscard]] std::uint8_t read(bool q, std::int64_t now);
  void write(std::uint8_t value, bool q, std::int64_t now);
  [[nodiscard]] bool flag_low(std::int64_t now);
  void catch_up(std::int64_t now);
  [[nodiscard]] bool busy() const;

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
  void write_latch(std::uint8_t value);

  devices::Wd1772 controller_;
  std::array<devices::FloppyDrive, kDrives> drives_;
  std::array<ComxDiskSlot, kDrives> slots_;
  std::uint8_t latch_ = 0;
  std::int64_t caught_up_ = 0;
  mutable std::array<CachedReport, kDrives> reports_;
};

} // namespace vitrine::cores

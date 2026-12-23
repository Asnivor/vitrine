// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/bk/disks.h"

#include "devices/storage/floppy/analysis/disk_info.h"

namespace vitrine::cores::bk {
namespace {

constexpr int kStepMilliseconds = 6;

// 800K: eighty cylinders, two sides, ten sectors of 512 bytes. The gap is the disk ROM's own for this format.
constexpr devices::DiskGeometry kGeometry{80, 2, 10, 512, 1, 36};

const std::vector<std::string>& extensions() {
  static const std::vector<std::string> kExtensions = {"bkd", "img", "dsk"};
  return kExtensions;
}

} // namespace

Disks::Disks(std::int64_t clock_hz)
    : drives_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525),
              devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525)},
      slots_{DiskSlot({slot_id(0), "Disk drive A", extensions()}, kGeometry, drives_[0]),
             DiskSlot({slot_id(1), "Disk drive B", extensions()}, kGeometry, drives_[1])} {
  controller_.connect({&drives_[0], &drives_[1]}, clock_hz);
}

void Disks::attach(SlotBay& bay) {
  for (DiskSlot& slot : slots_) {
    bay.attach(slot);
  }
}

void Disks::sync_state(emu::StateArchive& archive) {
  archive.section("bk_disks", 1, [&] {
    for (DiskSlot& slot : slots_) {
      slot.sync_state(archive);
    }
    for (auto& drive : drives_) {
      drive.sync_state(archive);
    }
    controller_.sync_state(archive);
  });
}

std::vector<emu::DriveActivity::Drive> Disks::drives() const {
  std::vector<Drive> out;
  for (const auto& drive : drives_) {
    Drive activity;
    activity.kind = "5.25inch";
    activity.motor = drive.motor_on;
    activity.disk = drive.disk != nullptr;
    activity.steps = drive.steps_taken;
    activity.step_ms = kStepMilliseconds;
    out.push_back(activity);
  }
  return out;
}

emu::DiskInfo::Live Disks::disk_live(int drive) const {
  const auto& unit = drives_[static_cast<std::size_t>(drive) % kDrives];
  return {unit.current_cylinder(), unit.motor_on};
}

std::optional<emu::DiskInfo::Report> Disks::disk_report(int drive) const {
  const std::size_t index = static_cast<std::size_t>(drive) % kDrives;
  const devices::FluxDisk* disk = drives_[index].disk.get();
  if (disk == nullptr) {
    return std::nullopt;
  }
  CachedReport& cached = reports_[index];
  if (disk != cached.disk || disk->changes() != cached.changes) {
    cached.disk = disk;
    cached.changes = disk->changes();
    cached.report = devices::disk_info_report(devices::analyse_disk(*disk), slots_[index].current_name());
  }
  return cached.report;
}

} // namespace vitrine::cores::bk

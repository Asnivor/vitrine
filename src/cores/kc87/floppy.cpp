// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/kc87/floppy.h"

#include "devices/storage/floppy/analysis/disk_info.h"

#include <algorithm>

namespace vitrine::cores::kc87 {
namespace {

constexpr std::uint8_t kFirstMotor = 0x01;
constexpr std::uint8_t kTerminalCount = 0x10;
constexpr std::uint8_t kChipReset = 0x20;

constexpr int kStepMilliseconds = 6;
constexpr std::int64_t kLongestClock = 100'000;

// CP/A's own format on 5.25-inch disks: five sectors of 1K, 800K in all. The images people keep are its sectors.
constexpr devices::DiskGeometry kGeometry{80, 2, 5, 1024, 1, 50};

emu::MediaSlot slot(std::size_t drive) {
  return {"disk" + std::to_string(drive + 1),
          std::string("Disk drive ") + static_cast<char>('A' + drive),
          {"img", "dsk", "edsk", "td0", "imd", "hfe"}};
}

} // namespace

FloppyModule::FloppyModule(std::int64_t clock_hz)
    : drives_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525),
              devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525)},
      slots_{DiskSlot(slot(0), kGeometry, drives_[0]), DiskSlot(slot(1), kGeometry, drives_[1])} {
  controller_.drives = {&drives_[0], &drives_[1], nullptr, nullptr};
  controller_.configure_timing(clock_hz);
  controller_.reset();
}

void FloppyModule::attach(SlotBay& bay) {
  for (DiskSlot& disk : slots_) {
    bay.attach(disk);
  }
}

void FloppyModule::reset(std::int64_t now) {
  catch_up(now);
  controller_.reset();
  control_ = 0;
  for (auto& drive : drives_) {
    drive.motor_on = false;
  }
}

void FloppyModule::catch_up(std::int64_t now) {
  std::int64_t left = now - caught_up_;
  caught_up_ = now;
  while (left > 0) {
    const std::int64_t step = std::min(left, kLongestClock);
    controller_.clock(static_cast<int>(step));
    left -= step;
  }
}

std::uint8_t FloppyModule::read_port(std::uint8_t port, std::int64_t now) {
  if ((port & 0xF8) != 0x98) {
    return 0xFF; // the extra register can only be written
  }
  catch_up(now);
  return (port & 1) != 0 ? controller_.read_data() : controller_.read_status();
}

void FloppyModule::write_port(std::uint8_t port, std::uint8_t value, std::int64_t now) {
  catch_up(now);
  if ((port & 0xF8) == 0x98) {
    if ((port & 1) != 0) {
      controller_.write_data(value);
    }
    return;
  }
  const auto rising = static_cast<std::uint8_t>(value & ~control_);
  control_ = value;
  for (std::size_t drive = 0; drive < kDrives; ++drive) {
    drives_[drive].motor_on = (value & (kFirstMotor << drive)) != 0;
  }
  if ((rising & kTerminalCount) != 0) {
    controller_.terminal_count();
  }
  if ((rising & kChipReset) != 0) {
    controller_.reset();
  }
}

void FloppyModule::sync_state(emu::StateArchive& archive) {
  archive.section("kc87_floppy", 1, [&] {
    archive.sync("caught_up", caught_up_);
    archive.sync("control", control_);
    for (DiskSlot& disk : slots_) {
      disk.sync_state(archive);
    }
    controller_.sync_state(archive);
    for (auto& drive : drives_) {
      drive.sync_state(archive);
    }
  });
}

std::vector<emu::DriveActivity::Drive> FloppyModule::drives() const {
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

emu::DiskInfo::Live FloppyModule::disk_live(int drive) const {
  const auto& unit = drives_[static_cast<std::size_t>(drive) % kDrives];
  return {unit.current_cylinder(), unit.motor_on};
}

std::optional<emu::DiskInfo::Report> FloppyModule::disk_report(int drive) const {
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

} // namespace vitrine::cores::kc87

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The ports are those that the ROMs use (T-BASIC's at &16A5, the Pasopia 7's BIOS at &61CC and after).

#include "cores/pasopia/disk_unit.h"

#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"

#include <algorithm>

namespace vitrine::cores::pasopia {
namespace {

enum Port { kTerminalCountOff = 0, kTerminalCount = 2, kStatus = 4, kData = 5, kControl = 6 };

constexpr std::uint8_t kMotor = 0x40;     // written to the control port
constexpr std::uint8_t kReset = 0x80;
constexpr std::uint8_t kInterrupt = 0x80; // read from it

constexpr std::int64_t kLongestClock = 100'000;
constexpr devices::DiskGeometry kGeometry{35, 2, 16, 256, 1, 54};

// A 5.25" drive, 6 ms a step. Disks formatted to 40 tracks turn up, so it goes past the 35 it was sold with.
constexpr int kStepMilliseconds = 6;

const std::vector<std::string>& extensions() {
  static const std::vector<std::string> kExtensions = {"img", "d88", "dsk", "d77", "imd", "td0", "hfe"};
  return kExtensions;
}

} // namespace

DiskUnit::DiskUnit(std::int64_t clock_hz)
    : drives_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525Pc360),
              devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525Pc360)},
      slots_{DiskSlot({slot_id(0), "Disk drive 1", extensions()}, kGeometry, drives_[0]),
             DiskSlot({slot_id(1), "Disk drive 2", extensions()}, kGeometry, drives_[1])} {
  controller_.drives = {&drives_[0], &drives_[1], nullptr, nullptr};
  controller_.configure_timing(clock_hz);
  controller_.reset();
}

void DiskUnit::attach(SlotBay& bay) {
  for (DiskSlot& slot : slots_) {
    bay.attach(slot);
  }
}

void DiskUnit::reset(std::int64_t now) {
  catch_up(now);
  controller_.reset();
  in_reset_ = false;
  for (auto& drive : drives_) {
    drive.motor_on = false;
  }
}

void DiskUnit::catch_up(std::int64_t now) {
  std::int64_t left = now - caught_up_;
  caught_up_ = now;
  while (left > 0) {
    const std::int64_t step = std::min(left, kLongestClock);
    controller_.clock(static_cast<int>(step));
    left -= step;
  }
}

std::uint8_t DiskUnit::read(int port, std::int64_t now) {
  catch_up(now);
  switch (port) {
  case kStatus:
    return in_reset_ ? std::uint8_t{0} : controller_.read_status();
  case kData:
    return controller_.read_data();
  case kControl:
    return controller_.int_pending() ? kInterrupt : std::uint8_t{0};
  default:
    return 0xFF;
  }
}

void DiskUnit::write(int port, std::uint8_t value, std::int64_t now) {
  catch_up(now);
  switch (port) {
  case kTerminalCount:
    controller_.terminal_count();
    break;
  case kData:
    if (!in_reset_) {
      controller_.write_data(value);
    }
    break;
  case kControl:
    in_reset_ = (value & kReset) != 0;
    if (in_reset_) {
      controller_.reset();
    }
    for (auto& drive : drives_) {
      drive.motor_on = (value & kMotor) != 0;
    }
    break;
  case kTerminalCountOff:
  default:
    break;
  }
}

void DiskUnit::sync_state(emu::StateArchive& archive) {
  archive.section("disk_unit", 1, [&] {
    archive.sync("caught_up", caught_up_);
    archive.sync("in_reset", in_reset_);
    for (DiskSlot& slot : slots_) {
      slot.sync_state(archive);
    }
    controller_.sync_state(archive);
    for (auto& drive : drives_) {
      drive.sync_state(archive);
    }
  });
}

std::vector<emu::DriveActivity::Drive> DiskUnit::drives() const {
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

emu::DiskInfo::Live DiskUnit::disk_live(int drive) const {
  const auto& unit = drives_[static_cast<std::size_t>(drive) % kDrives];
  return {unit.current_cylinder(), unit.motor_on};
}

std::optional<emu::DiskInfo::Report> DiskUnit::disk_report(int drive) const {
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

} // namespace vitrine::cores::pasopia

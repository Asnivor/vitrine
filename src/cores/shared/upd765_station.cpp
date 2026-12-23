// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/upd765_station.h"

#include "devices/storage/floppy/analysis/disk_info.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores {
namespace {

constexpr std::int64_t kLongestClock = 100'000;

} // namespace

Upd765Station::Upd765Station(Setup setup, std::int64_t clock_hz)
    : drives_{devices::FloppyDrive(setup.drive), devices::FloppyDrive(setup.drive)},
      slots_{DiskSlot({slot_id(0), "Disk drive 1", setup.extensions}, setup.geometry, drives_[0]),
             DiskSlot({slot_id(1), "Disk drive 2", setup.extensions}, setup.geometry, drives_[1])},
      step_ms_(setup.step_ms) {
  controller_.drives = {&drives_[0], &drives_[1], nullptr, nullptr};
  controller_.configure_timing(clock_hz);
  controller_.reset();
}

void Upd765Station::attach(SlotBay& bay) {
  for (DiskSlot& slot : slots_) {
    bay.attach(slot);
  }
}

void Upd765Station::reset(std::int64_t now) {
  catch_up(now);
  controller_.reset();
  set_motors(false);
}

void Upd765Station::set_motors(bool on) {
  for (auto& drive : drives_) {
    drive.motor_on = on;
  }
}

void Upd765Station::catch_up(std::int64_t now) {
  std::int64_t left = now - caught_up_;
  caught_up_ = now;
  while (left > 0) {
    const std::int64_t step = std::min(left, kLongestClock);
    controller_.clock(static_cast<int>(step));
    left -= step;
  }
}

void Upd765Station::sync_state(emu::StateArchive& archive) {
  archive.sync("caught_up", caught_up_);
  for (DiskSlot& slot : slots_) {
    slot.sync_state(archive);
  }
  controller_.sync_state(archive);
  for (auto& drive : drives_) {
    drive.sync_state(archive);
  }
}

std::vector<emu::DriveActivity::Drive> Upd765Station::drives() const {
  std::vector<Drive> out;
  for (const auto& drive : drives_) {
    Drive activity;
    activity.kind = "5.25inch";
    activity.motor = drive.motor_on;
    activity.disk = drive.disk != nullptr;
    activity.steps = drive.steps_taken;
    activity.step_ms = step_ms_;
    out.push_back(activity);
  }
  return out;
}

emu::DiskInfo::Live Upd765Station::disk_live(int drive) const {
  const auto& unit = drives_[static_cast<std::size_t>(drive) % kDrives];
  return {unit.current_cylinder(), unit.motor_on};
}

std::optional<emu::DiskInfo::Report> Upd765Station::disk_report(int drive) const {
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

} // namespace vitrine::cores

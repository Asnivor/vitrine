// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/upd765_station.h"

#include "devices/storage/floppy/analysis/disk_info.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores {

Upd765Station::Upd765Station(FluxStationSetup setup, std::string sound)
    : setup_(std::move(setup)), sound_(std::move(sound)),
      drives_{devices::FloppyDrive(setup_.profile(nullptr)), devices::FloppyDrive(setup_.profile(nullptr))},
      slots_{FluxSlot({slot_id(0), "Disk drive 0", setup_.extensions}, setup_, drives_[0]),
             FluxSlot({slot_id(1), "Disk drive 1", setup_.extensions}, setup_, drives_[1])} {
  controller_.drives[0] = &drives_[0];
  controller_.drives[1] = &drives_[1];
  controller_.configure_timing(setup_.clock_hz);
  controller_.reset();
}

void Upd765Station::attach(SlotBay& bay) {
  for (FluxSlot& slot : slots_) {
    bay.attach(slot);
  }
}

void Upd765Station::reset(std::int64_t now) {
  catch_up(now);
  controller_.reset();
}

void Upd765Station::catch_up(std::int64_t now) {
  constexpr std::int64_t kLongestClock = 100'000;
  std::int64_t left = now - caught_up_;
  caught_up_ = now;
  while (left > 0) {
    const std::int64_t step = std::min(left, kLongestClock);
    controller_.clock(static_cast<int>(step));
    left -= step;
  }
}

void Upd765Station::motors(bool on) {
  for (devices::FloppyDrive& drive : drives_) {
    drive.motor_on = on;
  }
}

void Upd765Station::sync_state(emu::StateArchive& archive) {
  archive.section("upd765_station", 1, [&] {
    archive.sync("caught_up", caught_up_);
    for (FluxSlot& slot : slots_) {
      slot.sync_state(archive);
    }
    controller_.sync_state(archive);
    for (devices::FloppyDrive& drive : drives_) {
      drive.sync_state(archive);
    }
  });
}

std::vector<emu::DriveActivity::Drive> Upd765Station::drives() const {
  std::vector<Drive> out;
  for (const devices::FloppyDrive& drive : drives_) {
    Drive activity;
    activity.kind = sound_;
    activity.motor = drive.motor_on && drive.disk != nullptr;
    activity.disk = drive.disk != nullptr;
    activity.steps = drive.steps_taken;
    activity.step_ms = std::max(1, drive.track_to_track_ms());
    out.push_back(activity);
  }
  return out;
}

emu::DiskInfo::Live Upd765Station::disk_live(int drive) const {
  const devices::FloppyDrive& unit = drives_[static_cast<std::size_t>(drive) % drives_.size()];
  return {unit.current_cylinder(), unit.motor_on};
}

std::optional<emu::DiskInfo::Report> Upd765Station::disk_report(int drive) const {
  const std::size_t index = static_cast<std::size_t>(drive) % drives_.size();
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

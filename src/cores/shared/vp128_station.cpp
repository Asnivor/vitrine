// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/vp128_station.h"

#include "devices/storage/floppy/analysis/disk_info.h"

#include <utility>

namespace vitrine::cores {
namespace {

constexpr int kStepMilliseconds = 6;

// 800K: eighty cylinders, two sides, ten sectors of 512 bytes. The gaps are those the machines' ROMs format with, and
// they write no index mark: with one, the UKNC's ROM never finds sector 1.
constexpr devices::DiskGeometry kGeometry{80, 2, 10, 512, 1, 36, 32};

} // namespace

Vp128Station::Vp128Station(std::string state_name, devices::K1801Vp128::Wiring wiring, std::vector<std::string> labels,
                           const std::vector<std::string>& extensions, std::int64_t clock_hz)
    : state_name_(std::move(state_name)) {
  std::vector<devices::FloppyDrive*> drives;
  for (std::string& label : labels) {
    units_.push_back(
        std::make_unique<Unit>(emu::MediaSlot{slot_id(units_.size()), std::move(label), extensions}, kGeometry));
    drives.push_back(&units_.back()->drive);
  }
  controller_.connect(drives, clock_hz, wiring);
}

void Vp128Station::attach(SlotBay& bay) {
  for (const auto& unit : units_) {
    bay.attach(unit->slot);
  }
}

void Vp128Station::sync_state(emu::StateArchive& archive) {
  archive.section(state_name_, 1, [&] {
    for (const auto& unit : units_) {
      unit->slot.sync_state(archive);
    }
    for (const auto& unit : units_) {
      unit->drive.sync_state(archive);
    }
    controller_.sync_state(archive);
  });
}

std::vector<emu::DriveActivity::Drive> Vp128Station::drives() const {
  std::vector<Drive> out;
  for (const auto& unit : units_) {
    const devices::FloppyDrive& drive = unit->drive;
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

emu::DiskInfo::Live Vp128Station::disk_live(int drive) const {
  const auto& unit = units_[static_cast<std::size_t>(drive) % units_.size()]->drive;
  return {unit.current_cylinder(), unit.motor_on};
}

std::optional<emu::DiskInfo::Report> Vp128Station::disk_report(int drive) const {
  Unit& unit = *units_[static_cast<std::size_t>(drive) % units_.size()];
  const devices::FluxDisk* disk = unit.drive.disk.get();
  if (disk == nullptr) {
    return std::nullopt;
  }
  if (disk != unit.reported_disk || disk->changes() != unit.reported_changes) {
    unit.reported_disk = disk;
    unit.reported_changes = disk->changes();
    unit.report = devices::disk_info_report(devices::analyse_disk(*disk), unit.slot.current_name());
  }
  return unit.report;
}

} // namespace vitrine::cores

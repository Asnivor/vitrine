// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/cortex/disk_unit.h"

#include "common/hash.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/cortex_dsk/cortex_dsk.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"

#include <algorithm>
#include <span>
#include <stdexcept>
#include <utility>

namespace vitrine::cores::cortex {

// ---- DiskSlot ----

std::size_t DiskSlot::add(std::vector<std::uint8_t> image, std::string name) {
  std::shared_ptr<devices::FluxDisk> disk;
  try {
    disk = std::make_shared<devices::FluxDisk>(devices::is_flux_image(image) ? devices::load_disk_image(image)
                                                                             : devices::flux_from_cortex(image));
  } catch (const devices::DiskFormatError& error) {
    throw std::runtime_error(error.what());
  }
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  return enqueue(std::move(name), hash, std::move(disk));
}

std::optional<emu::MediaBay::Written> DiskSlot::written(std::size_t index) const {
  if (index >= queue_.entries().size() || !queue_.entries()[index].value->has_writes()) {
    return std::nullopt;
  }
  const auto& entry = queue_.entries()[index];
  if (auto captured = devices::written_capture(*entry.value, entry.name)) {
    return captured;
  }
  emu::MediaBay::Written written;
  written.image = devices::cortex_from_flux(*entry.value);
  written.extension = "dsk";
  return written;
}

std::optional<std::vector<std::uint8_t>> DiskSlot::merge_files(std::span<const emu::NamedFile> files) const {
  return devices::merge_flux_streams(files);
}

std::optional<bool> DiskSlot::write_protected() const {
  const auto* entry = queue_.current_entry();
  return entry != nullptr ? std::optional<bool>(entry->value->write_protected) : std::nullopt;
}

bool DiskSlot::set_write_protected(bool on) {
  auto* entry = queue_.current_entry();
  if (entry == nullptr) {
    return false;
  }
  entry->value->write_protected = on;
  return true;
}

std::string DiskSlot::current_name() const {
  const auto* entry = queue_.current_entry();
  return entry != nullptr ? entry->name : std::string{};
}

void DiskSlot::changed(bool /*restored*/) {
  constexpr int kShortDisk = 42; // cylinders, with a few beyond the usual 40
  const auto* entry = queue_.current_entry();
  drive_.disk = entry != nullptr ? entry->value : nullptr;
  // A disk of 40 tracks is used in a drive of 40: each of the controller's steps is one of its tracks.
  drive_.set_profile(drive_.disk != nullptr && drive_.disk->cylinders() <= kShortDisk
                         ? devices::FloppyDriveProfile::kFloppy525Pc360
                         : devices::FloppyDriveProfile::kFloppy525);
}

void DiskSlot::sync_state(emu::StateArchive& archive) {
  archive.section("slot_" + slot_.id, 1, [&] {
    sync_queue(archive);
    for (auto& entry : queue_.entries()) {
      entry.value->sync_writes(archive);
    }
  });
}

// ---- DiskUnit ----

DiskUnit::DiskUnit(devices::Tms9909::Dma& dma, int clock_hz)
    : clock_hz_(clock_hz), controller_(dma), drives_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525),
                                                     devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525)},
      slots_{DiskSlot({"disk0", "Disk drive 0", devices::with_flux_extensions({"dsk"}), true}, drives_[0]),
             DiskSlot({"disk1", "Disk drive 1", devices::with_flux_extensions({"dsk"}), true}, drives_[1])} {
  controller_.drives = {&drives_[0], &drives_[1], nullptr, nullptr};
  controller_.configure_timing(clock_hz);
}

void DiskUnit::attach(SlotBay& bay) {
  for (DiskSlot& slot : slots_) {
    bay.attach(slot);
  }
}

void DiskUnit::reset() {
  controller_.reset();
  set_motor(false);
}

void DiskUnit::set_motor(bool on) {
  motor_ = on;
  running_ = 0;
  unused_ = 0;
  for (devices::FloppyDrive& drive : drives_) {
    drive.motor_on = on;
  }
}

void DiskUnit::catch_up(std::int64_t now) {
  constexpr int kSecondsUnused = 5;
  std::int64_t left = now - caught_up_;
  caught_up_ = now;
  const std::int64_t longest = clock_hz_ / 1000;
  while (left > 0 && (motor_ || controller_.busy())) {
    const std::int64_t part = std::min(left, longest);
    left -= part;
    controller_.clock(static_cast<int>(part));
    if (controller_.selected() >= 0) {
      if (!motor_) {
        set_motor(true);
      }
      unused_ = 0;
    } else {
      unused_ += part;
    }
    running_ += part;
    controller_.set_ready(motor_ && running_ >= clock_hz_);
    if (motor_ && unused_ >= std::int64_t{kSecondsUnused} * clock_hz_) {
      set_motor(false);
    }
  }
}

void DiskUnit::sync_state(emu::StateArchive& archive) {
  archive.section("disk_unit", 1, [&] {
    archive.sync("caught_up", caught_up_);
    archive.sync("motor", motor_);
    archive.sync("running", running_);
    archive.sync("unused", unused_);
    for (DiskSlot& slot : slots_) {
      slot.sync_state(archive);
    }
    controller_.sync_state(archive);
    for (devices::FloppyDrive& drive : drives_) {
      drive.sync_state(archive);
    }
  });
}

std::vector<emu::DriveActivity::Drive> DiskUnit::drives() const {
  std::vector<Drive> out;
  for (const devices::FloppyDrive& drive : drives_) {
    Drive activity;
    activity.kind = "5.25inch";
    activity.motor = drive.motor_on && drive.disk != nullptr;
    activity.disk = drive.disk != nullptr;
    activity.steps = drive.steps_taken;
    activity.step_ms = std::max(1, drive.track_to_track_ms());
    out.push_back(activity);
  }
  return out;
}

emu::DiskInfo::Live DiskUnit::disk_live(int drive) const {
  return {drives_[static_cast<std::size_t>(drive) % drives_.size()].current_cylinder(), motor_};
}

std::optional<emu::DiskInfo::Report> DiskUnit::disk_report(int drive) const {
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

} // namespace vitrine::cores::cortex

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/flux_station.h"

#include "common/hash.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>

namespace vitrine::cores {

// ---- FluxSlot ----

std::size_t FluxSlot::add(std::vector<std::uint8_t> image, std::string name) {
  std::shared_ptr<devices::FluxDisk> disk;
  try {
    const bool flux = devices::is_flux_image(image);
    disk = std::make_shared<devices::FluxDisk>(flux ? devices::load_disk_image(image) : setup_.load(image, name));
    if (flux && setup_.check) {
      setup_.check(*disk);
    }
  } catch (const devices::DiskFormatError& error) {
    throw std::runtime_error(error.what());
  }
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  return enqueue(std::move(name), hash, std::move(disk));
}

std::optional<emu::MediaBay::Written> FluxSlot::written(std::size_t index) const {
  if (index >= queue_.entries().size() || !queue_.entries()[index].value->has_writes()) {
    return std::nullopt;
  }
  const auto& entry = queue_.entries()[index];
  if (auto captured = devices::written_capture(*entry.value, entry.name)) {
    return captured;
  }
  if (setup_.save) {
    return setup_.save(*entry.value, entry.name);
  }
  // Always in the machine's own format, as a ".dsk" may be any of several; a file of another format is kept.
  auto image = devices::write_disk_image(*entry.value, {}, setup_.written_as);
  if (image && !entry.name.ends_with("." + image->extension)) {
    image->converted = true;
  }
  return image;
}

std::optional<std::vector<std::uint8_t>> FluxSlot::merge_files(std::span<const emu::NamedFile> files) const {
  return devices::merge_flux_streams(files);
}

std::optional<bool> FluxSlot::write_protected() const {
  const auto* entry = queue_.current_entry();
  return entry != nullptr ? std::optional<bool>(entry->value->write_protected) : std::nullopt;
}

bool FluxSlot::set_write_protected(bool on) {
  auto* entry = queue_.current_entry();
  if (entry == nullptr) {
    return false;
  }
  entry->value->write_protected = on;
  return true;
}

std::string FluxSlot::current_name() const {
  const auto* entry = queue_.current_entry();
  return entry != nullptr ? entry->name : std::string{};
}

void FluxSlot::changed(bool /*restored*/) {
  const auto* entry = queue_.current_entry();
  drive_.disk = entry != nullptr ? entry->value : nullptr;
  drive_.set_profile(setup_.profile(drive_.disk.get()));
  drive_.configure_timing(setup_.clock_hz);
}

void FluxSlot::sync_state(emu::StateArchive& archive) {
  archive.section("slot_" + slot_.id, 1, [&] {
    sync_queue(archive);
    for (auto& entry : queue_.entries()) {
      entry.value->sync_writes(archive);
    }
  });
}

// ---- FluxStation ----

FluxStation::FluxStation(FluxStationSetup setup)
    : setup_(std::move(setup)), reports_(static_cast<std::size_t>(setup_.drives)) {
  for (int index = 0; index < setup_.drives; ++index) {
    auto& drive = drives_.emplace_back(setup_.profile(nullptr));
    slots_.emplace_back(emu::MediaSlot{slot_id(index), "Disk drive " + std::to_string(index),
                                       devices::with_flux_extensions(setup_.extensions)},
                        setup_, drive);
    controller_.drives.at(static_cast<std::size_t>(index)) = &drive;
  }
  controller_.set_external_motor(true);
  controller_.configure_timing(setup_.clock_hz);
  controller_.reset();
}

void FluxStation::attach(SlotBay& bay) {
  for (FluxSlot& slot : slots_) {
    bay.attach(slot);
  }
}

void FluxStation::catch_up(std::int64_t now) {
  constexpr std::int64_t kLongestClock = 100'000;
  std::int64_t left = now - caught_up_;
  caught_up_ = now;
  while (left > 0) {
    const std::int64_t step = std::min(left, kLongestClock);
    controller_.clock(static_cast<int>(step));
    left -= step;
  }
}

void FluxStation::sync_state(emu::StateArchive& archive) {
  archive.section("flux_station", 1, [&] {
    archive.sync("caught_up", caught_up_);
    for (FluxSlot& slot : slots_) {
      slot.sync_state(archive);
    }
    controller_.sync_state(archive);
    for (auto& drive : drives_) {
      drive.sync_state(archive);
    }
  });
}

std::vector<emu::DriveActivity::Drive> FluxStation::drives() const {
  std::vector<Drive> out;
  for (const auto& drive : drives_) {
    Drive activity;
    activity.kind = "5.25inch"; // (the nearest there are sounds for, when it is an 8-inch one)
    activity.motor = drive.motor_on && drive.disk != nullptr;
    activity.disk = drive.disk != nullptr;
    activity.steps = drive.steps_taken;
    activity.step_ms = std::max(1, drive.track_to_track_ms());
    out.push_back(activity);
  }
  return out;
}

emu::DiskInfo::Live FluxStation::disk_live(int drive) const {
  const auto& unit = drives_[static_cast<std::size_t>(drive) % drives_.size()];
  return {unit.current_cylinder(), unit.motor_on};
}

std::optional<emu::DiskInfo::Report> FluxStation::disk_report(int drive) const {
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

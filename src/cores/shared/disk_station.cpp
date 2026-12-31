// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/disk_station.h"

#include "common/hash.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/d88/d88.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/media/fm_format.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <span>
#include <stdexcept>
#include <utility>

namespace vitrine::cores {
namespace {

constexpr int kStepMilliseconds = 6;

} // namespace

std::vector<std::uint8_t> raw_from_flux(const devices::FluxDisk& disk, const devices::DiskGeometry& geometry) {
  const auto sector_size = static_cast<std::size_t>(geometry.sector_size);
  const auto sectors = static_cast<std::size_t>(geometry.sectors_per_track);
  const auto heads = static_cast<std::size_t>(geometry.heads);
  std::vector<std::uint8_t> raw(static_cast<std::size_t>(geometry.cylinders) * heads * sectors * sector_size, 0);
  devices::WeakBitRng random;
  for (int cylinder = 0; cylinder < geometry.cylinders; ++cylinder) {
    for (int head = 0; head < geometry.heads; ++head) {
      const auto track = disk.track(cylinder, head);
      if (!track) {
        continue;
      }
      const std::size_t base =
          (static_cast<std::size_t>(cylinder) * heads + static_cast<std::size_t>(head)) * sectors * sector_size;
      const auto decoded = geometry.fm ? devices::fm_format::decode_sectors(*track, random)
                                       : devices::mfm_format::decode_sectors(*track, random);
      for (const auto& sector : decoded) {
        const int index = sector.r - geometry.first_sector_id;
        if (index < 0 || index >= geometry.sectors_per_track || !sector.has_data) {
          continue;
        }
        const std::size_t size = std::min(sector_size, sector.data.size());
        std::copy_n(sector.data.begin(), size,
                    raw.begin() + static_cast<std::ptrdiff_t>(base + static_cast<std::size_t>(index) * sector_size));
      }
    }
  }
  return raw;
}

// ---- DiskSlot ----

std::size_t DiskSlot::add(std::vector<std::uint8_t> image, std::string name) {
  std::shared_ptr<devices::FluxDisk> disk;
  try {
    disk =
        std::make_shared<devices::FluxDisk>(load_ ? load_(image, name) : devices::load_disk_image(image, &geometry_));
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
  const devices::FluxDisk& disk = *queue_.entries()[index].value;
  if (auto captured = devices::written_capture(disk, queue_.entries()[index].name)) {
    return captured;
  }
  const std::string& extension = slot_.extensions.front();
  if (extension == "edsk") {
    return emu::MediaBay::Written{devices::edsk_from_flux(disk), extension};
  }
  return emu::MediaBay::Written{extension == "d88" ? devices::d88_from_flux(disk) : raw_from_flux(disk, geometry_),
                                extension};
}

emu::MediaSlot DiskSlot::with_flux_images(emu::MediaSlot slot) {
  slot.extensions = devices::with_flux_extensions(std::move(slot.extensions));
  return slot;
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
  const auto* entry = queue_.current_entry();
  drive_.disk = entry != nullptr ? entry->value : nullptr;
  constexpr int kMost40TrackCylinders = 42; // a few disks have a track or two more
  const bool of_40_tracks = drive_.disk != nullptr && drive_.disk->cylinders() <= kMost40TrackCylinders;
  drive_.steps_per_track = two_steps_for_40_tracks_ && of_40_tracks ? 2 : 1;
}

void DiskSlot::sync_state(emu::StateArchive& archive) {
  archive.section("slot_" + slot_.id, 1, [&] {
    sync_queue(archive);
    for (auto& entry : queue_.entries()) {
      entry.value->sync_writes(archive);
    }
  });
}

// ---- DiskDrives ----

DiskDrives::DiskDrives(devices::DiskGeometry geometry, std::vector<std::string> extensions, DiskMechanism mechanism,
                       DiskSlot::Load load)
    : drives_{devices::FloppyDrive(mechanism.profile), devices::FloppyDrive(mechanism.profile)}, mechanism_(mechanism),
      slots_{DiskSlot({slot_id(static_cast<std::size_t>(mechanism.first_slot)),
                       mechanism.first_slot == 0 ? "Disk drive A" : "Disk drive C", extensions},
                      geometry, drives_[0], mechanism.two_steps_for_40_tracks, load),
             DiskSlot({slot_id(static_cast<std::size_t>(mechanism.first_slot + 1)),
                       mechanism.first_slot == 0 ? "Disk drive B" : "Disk drive D", extensions},
                      geometry, drives_[1], mechanism.two_steps_for_40_tracks, load)} {}

void DiskDrives::attach(SlotBay& bay) {
  for (std::size_t drive = 0; drive < fitted(); ++drive) {
    bay.attach(slots_[drive]);
  }
}

void DiskDrives::set_motors(bool on) {
  for (auto& drive : drives_) {
    drive.motor_on = on;
  }
}

std::vector<emu::DriveActivity::Drive> DiskDrives::drives() const {
  std::vector<Drive> out;
  for (std::size_t index = 0; index < fitted(); ++index) {
    const auto& drive = drives_[index];
    Drive activity;
    activity.kind = mechanism_.kind;
    activity.motor = drive.motor_on;
    activity.disk = drive.disk != nullptr;
    activity.steps = drive.steps_taken;
    activity.step_ms = kStepMilliseconds;
    out.push_back(activity);
  }
  return out;
}

emu::DiskInfo::Live DiskDrives::disk_live(int drive) const {
  const auto& unit = drives_[static_cast<std::size_t>(drive) % kDrives];
  return {unit.current_cylinder(), unit.motor_on};
}

std::optional<emu::DiskInfo::Report> DiskDrives::disk_report(int drive) const {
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

// ---- DiskStation ----

DiskStation::DiskStation(devices::DiskGeometry geometry, std::vector<std::string> extensions, std::int64_t clock_hz,
                         DiskMechanism mechanism, DiskSlot::Load load)
    : DiskDrives(geometry, std::move(extensions), mechanism, std::move(load)) {
  controller_.drives = {&drives_[0], mechanism.drives > 1 ? &drives_[1] : nullptr};
  controller_.paced_reads = true;
  controller_.configure_timing(clock_hz);
  controller_.reset();
}

void DiskStation::reset(std::int64_t now) {
  catch_up(now);
  controller_.reset();
  select(0, 0, true, false);
}

void DiskStation::select(int drive, int side, bool double_density, bool motor) {
  controller_.set_system(drive, side, double_density);
  set_motors(motor);
}

// ---- Upd765Station ----

Upd765Station::Upd765Station(devices::DiskGeometry geometry, std::vector<std::string> extensions, std::int64_t clock_hz,
                             DiskMechanism mechanism, DiskSlot::Load load)
    : DiskDrives(geometry, std::move(extensions), mechanism, std::move(load)) {
  for (auto& drive : drives_) {
    drive.configure_timing(clock_hz);
  }
  for (std::size_t drive = 0; drive < static_cast<std::size_t>(mechanism.drives); ++drive) {
    controller_.drives[static_cast<std::size_t>(mechanism.first_unit) + drive] = &drives_[drive];
  }
  controller_.configure_timing(clock_hz);
  controller_.reset();
}

void Upd765Station::reset(std::int64_t now) {
  catch_up(now);
  controller_.reset();
  set_motors(false);
}

} // namespace vitrine::cores

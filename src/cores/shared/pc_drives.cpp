// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/pc_drives.h"

#include "common/hash.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"

#include <algorithm>
#include <span>
#include <string_view>
#include <utility>

namespace vitrine::cores {
namespace {

std::string extension_of(const std::string& name) {
  const auto dot = name.find_last_of('.');
  std::string extension = dot == std::string::npos ? std::string{} : name.substr(dot + 1);
  std::ranges::transform(extension, extension.begin(), [](char character) {
    return character >= 'A' && character <= 'Z' ? static_cast<char>(character + ('a' - 'A')) : character;
  });
  return extension;
}

std::size_t bytes_of(const devices::DiskGeometry& disk) {
  return static_cast<std::size_t>(disk.cylinders) * static_cast<std::size_t>(disk.heads) *
         static_cast<std::size_t>(disk.sectors_per_track) * static_cast<std::size_t>(disk.sector_size);
}

} // namespace

// ---- floppy drives ----

PcDriveSlot::PcDriveSlot(emu::MediaSlot slot, const devices::FloppyDriveProfile& profile, std::string kind,
                         int clock_hz)
    : QueuedSlot(std::move(slot)), drive_(profile), kind_(std::move(kind)), clock_hz_(clock_hz) {
  drive_.configure_timing(clock_hz);
}

std::vector<std::string> PcDriveSlot::extensions() {
  return devices::with_flux_extensions({"img", "ima", "dsk", "flp", "imd", "td0"});
}

std::string PcDriveSlot::current_name() const {
  const auto* entry = queue_.current_entry();
  return entry != nullptr ? entry->name : std::string{};
}

void PcDriveSlot::run_to(std::int64_t now) {
  now_ = now;
  if (now >= arrival_) {
    load();
  }
}

std::size_t PcDriveSlot::add(std::vector<std::uint8_t> image, std::string name) {
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  const devices::DiskGeometry* own = nullptr;
  if (own_disk_ && bytes_of(*own_disk_) == image.size()) {
    own = &*own_disk_;
  } else {
    for (const devices::DiskGeometry& geometry : own_disks_) {
      if (bytes_of(geometry) == image.size()) {
        own = &geometry;
        break;
      }
    }
  }
  auto disk = std::make_shared<devices::PcDisk>(
      own != nullptr ? devices::PcDisk{devices::flux_from_pc_sectors(image, *own), *own, "img"}
                     : devices::load_pc_disk(image));
  return enqueue(std::move(name), hash, std::move(disk));
}

void PcDriveSlot::load() {
  arrival_ = kNever;
  const auto* entry = queue_.current_entry();
  drive_.disk = entry != nullptr ? std::shared_ptr<devices::FluxDisk>(entry->value, &entry->value->disk) : nullptr;
}

void PcDriveSlot::changed(bool restored) {
  // A disk put in place of another leaves the drive empty for as long as a hand takes, so that the machine sees it.
  if (!restored && drive_.disk != nullptr && queue_.current_entry() != nullptr) {
    drive_.disk = nullptr;
    arrival_ = now_ + clock_hz_ / 2;
  } else {
    load();
  }
}

std::optional<emu::MediaBay::Written> PcDriveSlot::written(std::size_t index) const {
  if (index >= queue_.size() || !queue_.entries()[index].value->disk.has_writes()) {
    return std::nullopt;
  }
  const devices::PcDisk& disk = *queue_.entries()[index].value;
  if (disk.geometry) {
    std::string extension = extension_of(queue_.entries()[index].name);
    if (std::ranges::find(slot_.extensions, extension) == slot_.extensions.end()) {
      extension = "img";
    }
    return devices::checked_disk(
        disk.disk, devices::pc_sectors_from_flux(disk.disk, *disk.geometry), extension,
        [&](std::span<const std::uint8_t> image) { return devices::flux_from_pc_sectors(image, *disk.geometry); });
  }
  return emu::MediaBay::Written{devices::hfe_from_flux(disk.disk), "hfe", true,
                                "saved as an HFE, which keeps the disk's tracks as they are"};
}

std::optional<std::vector<std::uint8_t>> PcDriveSlot::merge_files(std::span<const emu::NamedFile> files) const {
  return devices::merge_flux_streams(files);
}

std::optional<bool> PcDriveSlot::write_protected() const {
  const auto* entry = queue_.current_entry();
  return entry != nullptr ? std::optional(entry->value->disk.write_protected) : std::nullopt;
}

bool PcDriveSlot::set_write_protected(bool on) {
  const auto* entry = queue_.current_entry();
  if (entry == nullptr) {
    return false;
  }
  entry->value->disk.write_protected = on;
  return true;
}

void PcDriveSlot::sync_state(emu::StateArchive& archive) {
  archive.section("drive_" + slot_.id, 1, [&] {
    sync_queue(archive);
    archive.sync("now", now_);
    archive.sync("arrival", arrival_);
    for (auto& entry : queue_.entries()) {
      entry.value->disk.sync_writes(archive);
      archive.sync("protected", entry.value->disk.write_protected);
    }
    if (archive.is_reading()) {
      const auto* entry = queue_.current_entry();
      const bool in = entry != nullptr && arrival_ == kNever;
      drive_.disk = in ? std::shared_ptr<devices::FluxDisk>(entry->value, &entry->value->disk) : nullptr;
    }
    drive_.sync_state(archive);
  });
}

// ---- hard disks ----

std::vector<std::string> HardDiskSlot::extensions() { return {"hdd", "hdi", "vhd", "chd", "img"}; }

devices::DiskImage* HardDiskSlot::disk() const {
  const auto* entry = queue_.current_entry();
  return entry != nullptr ? entry->value.get() : nullptr;
}

std::size_t HardDiskSlot::add(std::vector<std::uint8_t> image, std::string name) {
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  return enqueue(std::move(name), hash, devices::DiskImage::open(std::move(image)));
}

std::optional<emu::MediaBay::Written> HardDiskSlot::written(std::size_t index) const {
  if (index >= queue_.size() || !queue_.entries()[index].value->has_writes()) {
    return std::nullopt;
  }
  const bool compressed = extension_of(queue_.entries()[index].name) == "chd";
  return emu::MediaBay::Written{queue_.entries()[index].value->contents(), "img", compressed,
                                compressed ? "saved as a plain image: a CHD can't be written" : ""};
}

void HardDiskSlot::sync_state(emu::StateArchive& archive) {
  archive.section("hard_disk_" + slot_.id, 1, [&] {
    sync_queue(archive);
    for (auto& entry : queue_.entries()) {
      entry.value->sync_writes(archive);
    }
  });
}

// ---- what is shown of them ----

void PcDriveReports::attach(const PcDriveSlot& slot) {
  slots_.push_back(&slot);
  reported_.emplace_back();
}

std::vector<emu::DriveActivity::Drive> PcDriveReports::drives() const {
  constexpr int kStepMilliseconds = 6;
  std::vector<Drive> list;
  for (const PcDriveSlot* slot : slots_) {
    const devices::FloppyDrive& drive = slot->drive();
    list.push_back({slot->kind(), drive.motor_on, drive.disk != nullptr, drive.steps_taken, kStepMilliseconds});
  }
  return list;
}

emu::DiskInfo::Live PcDriveReports::disk_live(int drive) const {
  const devices::FloppyDrive& unit = slots_.at(static_cast<std::size_t>(drive))->drive();
  return {unit.current_cylinder(), unit.motor_on};
}

std::optional<emu::DiskInfo::Report> PcDriveReports::disk_report(int drive) const {
  const auto index = static_cast<std::size_t>(drive);
  const PcDriveSlot& slot = *slots_.at(index);
  const devices::FluxDisk* disk = slot.drive().disk.get();
  if (disk == nullptr) {
    return std::nullopt;
  }
  Reported& last = reported_[index];
  if (last.disk != disk || last.changes != disk->changes()) {
    last = {disk, disk->changes(), devices::disk_info_report(devices::analyse_disk(*disk), slot.current_name())};
  }
  return last.report;
}

bool PcDriveReports::light_on() const {
  return hard_disk_busy_ || std::ranges::any_of(slots_, [](const PcDriveSlot* slot) {
           return slot->drive().motor_on && slot->drive().disk != nullptr;
         });
}

} // namespace vitrine::cores

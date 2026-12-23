// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/agat/disks.h"

#include "common/hash.h"

#include <algorithm>
#include <cctype>
#include <span>
#include <stdexcept>
#include <utility>

namespace vitrine::cores::agat {
namespace {

constexpr std::size_t kSmallSize = 143360; // 35 tracks of 16 sectors
constexpr std::size_t kLongestComment = 256;
constexpr int kStepMilliseconds = 6;

std::string extension_of(const std::string& name) {
  const auto dot = name.rfind('.');
  std::string extension = dot == std::string::npos ? std::string() : name.substr(dot + 1);
  std::ranges::transform(extension, extension.begin(), [](char letter) {
    return static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
  });
  return extension;
}

emu::MediaSlot disk_slot(std::size_t number) {
  const std::string digit = std::to_string(number + 1);
  return {"disk" + digit, "Disk " + digit, {"dsk", "do", "po", "nib", "im", "aim", "woz"}};
}

} // namespace

Disks::Disks(bool has_small, bool has_large)
    : has_small_(has_small), has_large_(has_large),
      slots_{{Slot(disk_slot(0), *this, 0), Slot(disk_slot(1), *this, 1)}} {}

void Disks::attach(SlotBay& bay) {
  for (Slot& slot : slots_) {
    bay.attach(slot);
  }
}

void Disks::reset() {
  small_.reset();
  large_.reset();
}

void Disks::sync_state(emu::StateArchive& archive) {
  archive.section("agat_disks", 1, [&] {
    for (Slot& slot : slots_) {
      slot.sync_state(archive);
    }
    small_.sync_state(archive);
    large_.sync_state(archive);
  });
}

std::vector<emu::DriveActivity::Drive> Disks::drives() const {
  std::vector<Drive> out;
  if (has_large_) {
    for (std::size_t index = 0; index < devices::Agat840::kDrives; ++index) {
      const auto& drive = large_.drive(index);
      out.push_back(
          {"5.25inch", large_.motor(index), drive.image != nullptr, drive.steps, kStepMilliseconds, drive.bumps});
    }
  }
  if (has_small_) {
    for (unsigned index = 0; index < kSlots; ++index) {
      const auto& drive = small_.drive(index);
      out.push_back(
          {"5.25inch", small_.motor(index), drive.image != nullptr, drive.steps, kStepMilliseconds, drive.bumps});
    }
  }
  return out;
}

emu::DiskInfo::Live Disks::disk_live(int drive) const {
  const auto index = static_cast<std::size_t>(drive);
  const AgatDisk* disk = slots_[index].disk();
  if (disk != nullptr && disk->small) {
    constexpr unsigned kQuarters = 4;
    const auto number = static_cast<unsigned>(drive);
    return {static_cast<int>(small_.drive(number).quarter_track / kQuarters), small_.motor(number)};
  }
  return {static_cast<int>(large_.drive(index).cylinder), large_.motor(index)};
}

std::optional<emu::DiskInfo::Report> Disks::disk_report(int drive) const {
  const Slot& slot = slots_[static_cast<std::size_t>(drive)];
  const AgatDisk* disk = slot.disk();
  if (disk == nullptr) {
    return std::nullopt;
  }
  Report report;
  report.name = slot.disk_name();
  if (disk->small) {
    report.cylinders = static_cast<int>(disk->small->cylinders());
    report.sides = 1;
    report.layout = disk->small->extension() == "woz"   ? "WOZ bitstream"
                    : disk->small->extension() == "nib" ? "Raw nibbles"
                                                        : "16 sectors of 256 bytes";
    return report;
  }
  report.cylinders = static_cast<int>(devices::agat_disk::kCylinders);
  report.sides = static_cast<int>(devices::agat_disk::kHeads);
  report.layout = "21 sectors of 256 bytes";
  for (std::size_t index = 0; index < devices::agat_disk::kTracks; ++index) {
    Track track;
    track.cylinder = static_cast<int>(index / devices::agat_disk::kHeads);
    track.side = static_cast<int>(index % devices::agat_disk::kHeads);
    std::uint8_t number = 0;
    for (const auto& found : disk->large->sectors(index)) {
      Sector sector;
      sector.c = static_cast<std::uint8_t>(track.cylinder);
      sector.h = static_cast<std::uint8_t>(track.side);
      sector.r = number;
      sector.n = 1;
      sector.bytes = static_cast<int>(devices::agat_disk::kSectorSize);
      sector.data_crc_error = found && !found->good;
      sector.no_data = !found;
      track.present = track.present || found.has_value();
      track.unusual = track.unusual || !found || !found->good || found->track != index;
      track.sectors.push_back(sector);
      ++number;
    }
    if (!track.present) {
      track.sectors.clear();
    }
    report.tracks.push_back(std::move(track));
  }
  return report;
}

std::string Disks::drive_slot_id(int drive) const { return slots_[static_cast<std::size_t>(drive)].slot().id; }

bool Disks::light_on() const { return small_.motor(0) || small_.motor(1) || large_.motor(0) || large_.motor(1); }

std::size_t Disks::Slot::add(std::vector<std::uint8_t> image, std::string name) {
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  const std::string extension = extension_of(name);
  AgatDisk disk;
  if (devices::agat_disk::Image::recognises(image)) {
    if (!disks_.has_large_) {
      throw std::runtime_error("This is an 840K disk, and the machine has no drive for it: see its drives setting.");
    }
    disk.large = std::make_unique<devices::agat_disk::Image>(devices::agat_disk::Image::load(image, extension));
  } else {
    if (!disks_.has_small_) {
      throw std::runtime_error("This is a 140K disk, and the machine has no drive for it: see its drives setting.");
    }
    if (image.size() > kSmallSize && image.size() <= kSmallSize + kLongestComment) {
      image.resize(kSmallSize); // some have a short comment at the end
    }
    disk.small = std::make_unique<devices::apple_disk::Image>(devices::apple_disk::Image::load(image, extension));
  }
  return enqueue(std::move(name), hash, std::move(disk));
}

std::optional<emu::MediaBay::Written> Disks::Slot::written(std::size_t index) const {
  if (index >= queue_.size()) {
    return std::nullopt;
  }
  const AgatDisk& disk = queue_.entries()[index].value;
  if (disk.small) {
    auto data = disk.small->export_image();
    if (!data) {
      return std::nullopt;
    }
    return emu::MediaBay::Written{std::move(*data), disk.small->extension()};
  }
  if (!disk.large->has_writes()) {
    return std::nullopt;
  }
  auto written = disk.large->export_image();
  return emu::MediaBay::Written{std::move(written.data), std::move(written.extension)};
}

std::optional<bool> Disks::Slot::write_protected() const {
  const AgatDisk* in = disk();
  if (in == nullptr) {
    return std::nullopt;
  }
  return in->small ? in->small->write_protected() : in->large->write_protected();
}

bool Disks::Slot::set_write_protected(bool on) {
  auto* entry = queue_.current_entry();
  if (entry == nullptr) {
    return false;
  }
  if (entry->value.small) {
    entry->value.small->set_write_protected(on);
  } else {
    entry->value.large->set_write_protected(on);
  }
  return true;
}

const AgatDisk* Disks::Slot::disk() const {
  const auto* entry = queue_.current_entry();
  return entry != nullptr ? &entry->value : nullptr;
}

std::string Disks::Slot::disk_name() const {
  const auto* entry = queue_.current_entry();
  return entry != nullptr ? entry->name : std::string();
}

void Disks::Slot::mount() {
  auto* entry = queue_.current_entry();
  disks_.small_.mount(static_cast<unsigned>(number_), entry != nullptr ? entry->value.small.get() : nullptr);
  disks_.large_.mount(number_, entry != nullptr ? entry->value.large.get() : nullptr);
}

void Disks::Slot::changed(bool /*restored*/) { mount(); }

void Disks::Slot::sync_state(emu::StateArchive& archive) {
  archive.section("slot_" + slot_.id, 1, [&] {
    sync_queue(archive);
    for (auto& entry : queue_.entries()) {
      if (entry.value.small) {
        entry.value.small->sync_state(archive);
      } else {
        entry.value.large->sync_state(archive);
      }
    }
    if (archive.is_reading()) {
      mount();
    }
  });
}

} // namespace vitrine::cores::agat

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/apple3/disk_drives.h"

#include "common/hash.h"

#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <utility>

namespace vitrine::cores::apple3 {
namespace {

using devices::apple_disk::Image;

constexpr int kStepMilliseconds = 6;
constexpr unsigned kQuarterTracks = 4;
constexpr std::uint8_t kNothing = 0xFF;

std::string extension_of(const std::string& name) {
  const std::size_t dot = name.rfind('.');
  std::string extension = dot == std::string::npos ? std::string() : name.substr(dot + 1);
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return extension;
}

} // namespace

// ---- a drive's disks ----
std::size_t DiskSlot::add(std::vector<std::uint8_t> image, std::string name) {
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  auto disk = std::make_shared<Image>(Image::load(image, extension_of(name)));
  return enqueue(std::move(name), hash, std::move(disk));
}

void DiskSlot::changed(bool /*restored*/) {
  const auto* entry = queue_.current_entry();
  controller_.mount(drive_, entry != nullptr ? entry->value.get() : nullptr);
}

std::optional<emu::MediaBay::Written> DiskSlot::written(std::size_t index) const {
  if (index >= queue_.size()) {
    return std::nullopt;
  }
  const Image& disk = *queue_.entries()[index].value;
  auto data = disk.export_image();
  if (!data) {
    return std::nullopt;
  }
  return emu::MediaBay::Written{std::move(*data), disk.extension()};
}

std::optional<bool> DiskSlot::write_protected() const {
  const auto* entry = queue_.current_entry();
  return entry != nullptr ? std::optional(entry->value->write_protected()) : std::nullopt;
}

bool DiskSlot::set_write_protected(bool on) {
  auto* entry = queue_.current_entry();
  if (entry == nullptr) {
    return false;
  }
  entry->value->set_write_protected(on);
  return true;
}

std::optional<emu::DiskInfo::Report> DiskSlot::report() const {
  const auto* entry = queue_.current_entry();
  if (entry == nullptr) {
    return std::nullopt;
  }
  const std::string& extension = entry->value->extension();
  emu::DiskInfo::Report report;
  report.name = entry->name;
  report.cylinders = static_cast<int>(entry->value->cylinders());
  report.sides = 1;
  report.layout = extension == "woz"   ? "WOZ bitstream"
                  : extension == "a2r" ? "A2R flux"
                  : extension == "nib" ? "Raw nibbles"
                                       : "16 sectors of 256 bytes";
  return report;
}

void DiskSlot::sync_state(emu::StateArchive& archive) {
  archive.section("slot_" + slot_.id, 1, [&] {
    sync_queue(archive);
    for (std::size_t index = 0; index < queue_.size(); ++index) {
      queue_.entries()[index].value->sync_state(archive);
    }
  });
}

// ---- the drives ----
DiskDrives::DiskDrives(unsigned fitted, const std::string& first) : fitted_(std::clamp(fitted, 1u, kMostDrives)) {
  for (unsigned drive = 0; drive < fitted_; ++drive) {
    const std::string label = drive == 0 ? first : "Disk drive " + std::to_string(drive + 1);
    slots_[drive] = std::make_unique<DiskSlot>(emu::MediaSlot{slot_id(drive), label, {"dsk", "do", "po", "nib", "woz", "a2r"}},
                                               controller_, drive);
  }
}

void DiskDrives::attach(SlotBay& bay) {
  for (unsigned drive = 0; drive < fitted_; ++drive) {
    bay.attach(*slots_[drive]);
  }
}

void DiskDrives::reset() {
  controller_.reset();
  outside_ = 0;
  internal_ = false;
  select();
}

void DiskDrives::select() { controller_.select(internal_ ? 0 : outside_); }

std::uint8_t DiskDrives::access(unsigned port, bool writing, std::uint8_t value) {
  constexpr unsigned kInternal = 10;
  constexpr unsigned kOutside = 11;
  const std::uint8_t result = controller_.access(port, kNothing, writing, value);
  if (port == kInternal || port == kOutside) {
    internal_ = port == kInternal;
    select();
  }
  return result;
}

void DiskDrives::choose(unsigned port) {
  constexpr unsigned kLines = 2;
  const unsigned line = port / 2;
  if (line >= kLines) {
    return; // a second line to enable the drives, and the side: these drives have neither
  }
  const unsigned bit = 1u << line;
  outside_ = port % 2 != 0 ? outside_ | bit : outside_ & ~bit;
  select();
}

void DiskDrives::sync_state(emu::StateArchive& archive) {
  archive.section("Apple3Disks", 1, [&] {
    for (unsigned drive = 0; drive < fitted_; ++drive) {
      slots_[drive]->sync_state(archive);
    }
    archive.sync("outside", outside_);
    archive.sync("internal", internal_);
    if (archive.is_reading()) {
      outside_ %= kMostDrives;
    }
    controller_.sync_state(archive);
  });
}

std::vector<emu::DriveActivity::Drive> DiskDrives::drives() const {
  std::vector<Drive> drives;
  for (unsigned index = 0; index < fitted_; ++index) {
    const auto& drive = controller_.drive(index);
    drives.push_back(
        {"5.25inch", controller_.motor(index), drive.image != nullptr, drive.steps, kStepMilliseconds, drive.bumps});
  }
  return drives;
}

emu::DiskInfo::Live DiskDrives::disk_live(int drive) const {
  if (drive < 0 || drive >= disk_drives()) {
    return {};
  }
  const auto index = static_cast<unsigned>(drive);
  return {static_cast<int>(controller_.drive(index).quarter_track / kQuarterTracks), controller_.motor(index)};
}

std::optional<emu::DiskInfo::Report> DiskDrives::disk_report(int drive) const {
  return drive >= 0 && drive < disk_drives() ? slots_[static_cast<std::size_t>(drive)]->report() : std::nullopt;
}

bool DiskDrives::light_on() const {
  for (unsigned drive = 0; drive < fitted_; ++drive) {
    if (controller_.motor(drive)) {
      return true;
    }
  }
  return false;
}

} // namespace vitrine::cores::apple3

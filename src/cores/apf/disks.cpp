// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/apf/disks.h"

#include "common/hash.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/apf/apf_disk.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"

#include <algorithm>
#include <span>
#include <stdexcept>

namespace vitrine::cores::apf {
namespace {

constexpr int kStepMilliseconds = 6;
constexpr std::int64_t kLongestClock = 1'000'000;
constexpr std::uint8_t kSecondDrive = 0x08; // in the latch, where any other bit turns the motors
constexpr int kShortestCommandUs = 100; // an estimate: the ROM waits to see BUSY, after a restore on track 0 too
constexpr const char* kExtension = "dsk";

emu::MediaSlot drive_slot(const char* id, const char* name) {
  return {id, name, devices::with_flux_extensions({kExtension})};
}

} // namespace

// ---- DiskSlot ----

std::size_t DiskSlot::add(std::vector<std::uint8_t> image, std::string name) {
  if (!devices::is_apf_disk(image.size()) && !devices::is_known_disk_image(image)) {
    throw std::runtime_error("Not an APF disk image: it has 34 tracks of eight 256-byte sectors (69632 bytes).");
  }
  std::shared_ptr<devices::FluxDisk> disk;
  try {
    // an image of the machine's own, or one of the formats that say themselves how a track is recorded
    disk = std::make_shared<devices::FluxDisk>(devices::is_apf_disk(image.size())
                                                   ? devices::flux_from_apf_disk(image)
                                                   : devices::load_disk_image(image, nullptr));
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
  if (auto captured = devices::written_capture(*queue_.entries()[index].value, queue_.entries()[index].name)) {
    return captured;
  }
  return emu::MediaBay::Written{devices::apf_disk_from_flux(*queue_.entries()[index].value), kExtension};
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
}

void DiskSlot::sync_state(emu::StateArchive& archive) {
  archive.section("slot_" + slot_.id, 1, [&] {
    sync_queue(archive);
    for (auto& entry : queue_.entries()) {
      entry.value->sync_writes(archive);
    }
  });
}

// ---- DiskInterface ----

DiskInterface::DiskInterface(std::int64_t clock_hz)
    : drives_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525),
              devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525)},
      slots_{DiskSlot(drive_slot("disk1", "Disk drive 0"), drives_[0]),
             DiskSlot(drive_slot("disk2", "Disk drive 1"), drives_[1])} {
  controller_.drives = {&drives_[0], &drives_[1]};
  controller_.set_1771(true);
  controller_.set_inverted_bus(true);
  controller_.set_type1_commit_us(kShortestCommandUs);
  controller_.configure_timing(clock_hz);
  controller_.reset();
}

void DiskInterface::attach(SlotBay& bay) {
  for (DiskSlot& slot : slots_) {
    bay.attach(slot);
  }
}

void DiskInterface::reset(std::int64_t now) {
  catch_up(now);
  controller_.reset();
  select(0, now);
}

void DiskInterface::catch_up(std::int64_t now) {
  std::int64_t left = now - caught_up_;
  caught_up_ = now;
  while (left > 0) {
    const std::int64_t step = std::min(left, kLongestClock);
    controller_.clock(static_cast<int>(step));
    left -= step;
  }
}

std::uint8_t DiskInterface::read(int address, std::int64_t now) {
  catch_up(now);
  return controller_.read(address & 3);
}

void DiskInterface::write(int address, std::uint8_t value, std::int64_t now) {
  catch_up(now);
  controller_.write(address & 3, value);
}

void DiskInterface::select(std::uint8_t value, std::int64_t now) {
  catch_up(now);
  controller_.select((value & kSecondDrive) != 0 ? 1 : 0, 0, false);
  for (auto& drive : drives_) {
    drive.motor_on = (value & ~kSecondDrive) != 0;
  }
}

void DiskInterface::sync_state(emu::StateArchive& archive) {
  archive.section("apf_disks", 1, [&] {
    archive.sync("caught_up", caught_up_);
    for (DiskSlot& slot : slots_) {
      slot.sync_state(archive);
    }
    controller_.sync_state(archive);
    for (auto& drive : drives_) {
      drive.sync_state(archive);
    }
  });
}

std::vector<emu::DriveActivity::Drive> DiskInterface::drives() const {
  std::vector<Drive> out;
  for (const auto& drive : drives_) {
    Drive activity;
    activity.kind = "5.25inch";
    activity.motor = drive.motor_on && drive.disk != nullptr;
    activity.disk = drive.disk != nullptr;
    activity.steps = drive.steps_taken;
    activity.step_ms = kStepMilliseconds;
    out.push_back(activity);
  }
  return out;
}

emu::DiskInfo::Live DiskInterface::disk_live(int drive) const {
  const auto& unit = drives_[static_cast<std::size_t>(drive) % kDrives];
  return {unit.current_cylinder(), unit.motor_on};
}

std::optional<emu::DiskInfo::Report> DiskInterface::disk_report(int drive) const {
  const std::size_t index = static_cast<std::size_t>(drive) % kDrives;
  const devices::FluxDisk* disk = drives_[index].disk.get();
  if (disk == nullptr) {
    return std::nullopt;
  }
  return devices::disk_info_report(devices::analyse_disk(*disk), slots_[index].current_name());
}

std::string DiskInterface::drive_slot_id(int drive) const { return drive == 0 ? "disk1" : "disk2"; }

} // namespace vitrine::cores::apf

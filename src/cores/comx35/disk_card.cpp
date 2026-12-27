// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/comx35/disk_card.h"

#include "common/hash.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/comx/comx_disk.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"

#include <algorithm>
#include <span>
#include <stdexcept>
#include <utility>

namespace vitrine::cores {
namespace {

constexpr int kStepMilliseconds = 6;
constexpr std::int64_t kLongestClock = 100'000;

constexpr std::uint8_t kLatchRegister = 0x03;
constexpr std::uint8_t kLatchDrive1 = 0x04;
constexpr std::uint8_t kLatchDrive2 = 0x08;
constexpr std::uint8_t kLatchFlag = 0x10;
constexpr std::uint8_t kLatchSide = 0x20;

} // namespace

// ---- ComxDiskSlot ----

std::size_t ComxDiskSlot::add(std::vector<std::uint8_t> image, std::string name) {
  std::shared_ptr<devices::FluxDisk> disk;
  try {
    disk = std::make_shared<devices::FluxDisk>(
        devices::is_known_disk_image(image) ? devices::load_disk_image(image) : devices::flux_from_comx_disk(image));
  } catch (const devices::DiskFormatError& error) {
    throw std::runtime_error(error.what());
  }
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  return enqueue(std::move(name), hash, std::move(disk));
}

std::optional<emu::MediaBay::Written> ComxDiskSlot::written(std::size_t index) const {
  if (index >= queue_.entries().size() || !queue_.entries()[index].value->has_writes()) {
    return std::nullopt;
  }
  if (auto captured = devices::written_capture(*queue_.entries()[index].value, queue_.entries()[index].name)) {
    return captured;
  }
  return emu::MediaBay::Written{devices::comx_disk_from_flux(*queue_.entries()[index].value), "img"};
}

std::optional<std::vector<std::uint8_t>> ComxDiskSlot::merge_files(std::span<const emu::NamedFile> files) const {
  return devices::merge_flux_streams(files);
}

std::optional<bool> ComxDiskSlot::write_protected() const {
  const auto* entry = queue_.current_entry();
  return entry != nullptr ? std::optional<bool>(entry->value->write_protected) : std::nullopt;
}

bool ComxDiskSlot::set_write_protected(bool on) {
  auto* entry = queue_.current_entry();
  if (entry == nullptr) {
    return false;
  }
  entry->value->write_protected = on;
  return true;
}

std::string ComxDiskSlot::current_name() const {
  const auto* entry = queue_.current_entry();
  return entry != nullptr ? entry->name : std::string{};
}

void ComxDiskSlot::changed(bool /*restored*/) {
  const auto* entry = queue_.current_entry();
  drive_.disk = entry != nullptr ? entry->value : nullptr;
}

void ComxDiskSlot::sync_state(emu::StateArchive& archive) {
  archive.section("slot_" + slot_.id, 1, [&] {
    sync_queue(archive);
    for (auto& entry : queue_.entries()) {
      entry.value->sync_writes(archive);
    }
  });
}

// ---- ComxDiskCard ----

ComxDiskCard::ComxDiskCard(std::int64_t clock_hz)
    : drives_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525Pc360),
              devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525Pc360)},
      slots_{ComxDiskSlot({slot_id(0), "Disk drive 1", devices::with_flux_extensions({"img", "imd", "td0", "hfe"})},
                          drives_[0]),
             ComxDiskSlot({slot_id(1), "Disk drive 2", devices::with_flux_extensions({"img", "imd", "td0", "hfe"})},
                          drives_[1])} {
  controller_.set_1770(true);
  controller_.drives = {&drives_[0], &drives_[1]};
  controller_.configure_timing(clock_hz);
  controller_.reset();
}

void ComxDiskCard::attach(SlotBay& bay) {
  for (ComxDiskSlot& slot : slots_) {
    bay.attach(slot);
  }
}

void ComxDiskCard::reset(std::int64_t now) {
  catch_up(now);
  controller_.reset();
  write_latch(0);
}

void ComxDiskCard::catch_up(std::int64_t now) {
  std::int64_t left = now - caught_up_;
  caught_up_ = now;
  while (left > 0) {
    const std::int64_t step = std::min(left, kLongestClock);
    controller_.clock(static_cast<int>(step));
    left -= step;
  }
}

void ComxDiskCard::write_latch(std::uint8_t value) {
  latch_ = value;
  constexpr int kNoDrive = -1;
  const int drive = (value & kLatchDrive2) != 0 ? 1 : (value & kLatchDrive1) != 0 ? 0 : kNoDrive;
  controller_.select(drive, (value & kLatchSide) != 0 ? 1 : 0, false);
}

std::uint8_t ComxDiskCard::read(bool q, std::int64_t now) {
  catch_up(now);
  if (q) {
    return controller_.intrq() ? 0xFF : 0xFE;
  }
  return controller_.read(latch_ & kLatchRegister);
}

void ComxDiskCard::write(std::uint8_t value, bool q, std::int64_t now) {
  catch_up(now);
  if (q) {
    write_latch(value);
  } else {
    controller_.write(latch_ & kLatchRegister, value);
  }
}

bool ComxDiskCard::flag_low(std::int64_t now) {
  if ((latch_ & kLatchFlag) == 0) {
    return false;
  }
  catch_up(now);
  return !controller_.drq();
}

bool ComxDiskCard::busy() const { return controller_.busy(); }

void ComxDiskCard::sync_state(emu::StateArchive& archive) {
  archive.section("comx_disk_card", 1, [&] {
    archive.sync("caught_up", caught_up_);
    archive.sync("latch", latch_);
    for (ComxDiskSlot& slot : slots_) {
      slot.sync_state(archive);
    }
    controller_.sync_state(archive);
    for (auto& drive : drives_) {
      drive.sync_state(archive);
    }
  });
}

std::vector<emu::DriveActivity::Drive> ComxDiskCard::drives() const {
  std::vector<Drive> out;
  for (const auto& drive : drives_) {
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

emu::DiskInfo::Live ComxDiskCard::disk_live(int drive) const {
  const auto& unit = drives_[static_cast<std::size_t>(drive) % kDrives];
  return {unit.current_cylinder(), unit.motor_on};
}

std::optional<emu::DiskInfo::Report> ComxDiskCard::disk_report(int drive) const {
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

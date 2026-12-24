// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/heathkit/h17_drives.h"

#include "common/hash.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/h8d/h8d.h"

#include <span>
#include <stdexcept>
#include <utility>

namespace vitrine::cores::heathkit {
namespace {

constexpr int kStepMilliseconds = 20; // the Wangco drive's

} // namespace

// ---- H17Slot ----

std::size_t H17Slot::add(std::vector<std::uint8_t> image, std::string name) {
  std::shared_ptr<devices::HardSectorDisk> disk;
  try {
    disk = std::make_shared<devices::HardSectorDisk>(devices::read_h8d(image));
  } catch (const devices::DiskFormatError& error) {
    throw std::runtime_error(error.what());
  }
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  return enqueue(std::move(name), hash, std::move(disk));
}

std::optional<emu::MediaBay::Written> H17Slot::written(std::size_t index) const {
  if (index >= queue_.entries().size() || !queue_.entries()[index].value->has_writes()) {
    return std::nullopt;
  }
  return emu::MediaBay::Written{devices::write_h8d(*queue_.entries()[index].value), slot_.extensions.front()};
}

std::optional<bool> H17Slot::write_protected() const {
  const auto* entry = queue_.current_entry();
  return entry != nullptr ? std::optional<bool>(entry->value->write_protected) : std::nullopt;
}

bool H17Slot::set_write_protected(bool on) {
  auto* entry = queue_.current_entry();
  if (entry == nullptr) {
    return false;
  }
  entry->value->write_protected = on;
  return true;
}

std::string H17Slot::current_name() const {
  const auto* entry = queue_.current_entry();
  return entry != nullptr ? entry->name : std::string{};
}

void H17Slot::changed(bool /*restored*/) {
  const auto* entry = queue_.current_entry();
  drive_.disk = entry != nullptr ? entry->value : nullptr;
}

void H17Slot::sync_state(emu::StateArchive& archive) {
  archive.section("slot_" + slot_.id, 1, [&] {
    sync_queue(archive);
    for (auto& entry : queue_.entries()) {
      entry.value->sync_writes(archive);
    }
  });
}

// ---- H17Drives ----

H17Drives::H17Drives()
    : slots_{H17Slot({"disk1", "Disk drive SY0 (A)", {"h8d"}}, controller_.drive(0)),
             H17Slot({"disk2", "Disk drive SY1 (B)", {"h8d"}}, controller_.drive(1)),
             H17Slot({"disk3", "Disk drive SY2 (C)", {"h8d"}}, controller_.drive(2))} {}

void H17Drives::attach(SlotBay& bay) {
  for (H17Slot& slot : slots_) {
    bay.attach(slot);
  }
}

std::vector<emu::DriveActivity::Drive> H17Drives::drives() const {
  std::vector<Drive> list;
  for (std::size_t index = 0; index < slots_.size(); ++index) {
    const auto& drive = controller_.drive(index);
    Drive shown;
    shown.kind = "5.25inch";
    shown.motor = controller_.motor();
    shown.disk = drive.disk != nullptr;
    shown.steps = drive.steps;
    shown.step_ms = kStepMilliseconds;
    list.push_back(shown);
  }
  return list;
}

emu::DiskInfo::Live H17Drives::disk_live(int drive) const {
  return {controller_.drive(static_cast<std::size_t>(drive)).cylinder, controller_.motor()};
}

std::optional<emu::DiskInfo::Report> H17Drives::disk_report(int drive) const {
  const auto index = static_cast<std::size_t>(drive);
  const auto& disk = controller_.drive(index).disk;
  if (!disk) {
    return std::nullopt;
  }
  Report report;
  report.name = slots_[index].current_name();
  report.cylinders = disk->layout().cylinders;
  report.sides = disk->layout().sides;
  report.layout = "10 hard sectors of 256 bytes";
  report.boot_sector = true;
  for (int cylinder = 0; cylinder < report.cylinders; ++cylinder) {
    for (int side = 0; side < report.sides; ++side) {
      Track track;
      track.cylinder = cylinder;
      track.side = side;
      track.present = true;
      for (int number = 0; number < devices::kH8dSectors; ++number) {
        Sector sector;
        sector.c = static_cast<std::uint8_t>(cylinder);
        sector.h = static_cast<std::uint8_t>(side);
        sector.r = static_cast<std::uint8_t>(number);
        sector.n = 1;
        sector.bytes = static_cast<int>(devices::kH8dSectorSize);
        track.sectors.push_back(sector);
      }
      report.tracks.push_back(std::move(track));
    }
  }
  return report;
}

void H17Drives::sync_state(emu::StateArchive& archive) {
  archive.section("h17_drives", 1, [&] {
    for (H17Slot& slot : slots_) {
      slot.sync_state(archive);
    }
    controller_.sync_state(archive);
  });
}

} // namespace vitrine::cores::heathkit

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/luxor_drives.h"

#include "common/hash.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/formats/luxor/abc_disk.h"

#include <span>
#include <stdexcept>
#include <utility>

namespace vitrine::cores {
namespace {

constexpr const char* kRomSha1 = "61ad271de53152c1640c0b364fce46d1b0b4c7e2";
constexpr int kMiniStepMilliseconds = 12;
constexpr int kLargeStepMilliseconds = 3;

// The tracks and sides that tell the units' disks apart: 40 on one side, 80 on two, 77 on two with 26 sectors.
constexpr int kMostTracksOf830 = 45;
constexpr std::size_t kLongTrackCells = 130'000; // an 8-inch track at 500 kbit/s holds 166,667; a 5.25-inch one 100,000

} // namespace

std::optional<LuxorDrives::Unit> LuxorDrives::unit_named(std::string_view name) {
  for (const Unit unit : {Unit::Abc830, Unit::Abc832, Unit::Abc838}) {
    if (name == unit_name(unit)) {
      return unit;
    }
  }
  return std::nullopt;
}

const char* LuxorDrives::unit_name(Unit unit) {
  switch (unit) {
  case Unit::Abc832:
    return "abc832";
  case Unit::Abc838:
    return "abc838";
  case Unit::Abc830:
  default:
    return "abc830";
  }
}

emu::FirmwareRequirement LuxorDrives::firmware(const std::string& core, bool required) {
  const char* label = "ABC 830/832/838 disk controller ROM (55 21046)";
  return {core + ".fdc", label, required, {{kRomSha1, devices::Luxor5521046::kRomBytes, label}}};
}

std::vector<std::uint8_t> LuxorDrives::find_rom(const std::string& core, const emu::CoreCreateParams& params) {
  auto rom = params.firmware ? params.firmware(core + ".fdc") : std::nullopt;
  if (!rom || rom->size() != devices::Luxor5521046::kRomBytes) {
    throw std::runtime_error("The ABC disk drives need their controller's firmware (" + core +
                             ".fdc): see the firmware manager, or choose no disk drives.");
  }
  return std::move(*rom);
}

LuxorDrives::Unit LuxorDrives::unit_for(const devices::FluxDisk& disk) {
  if (disk.cylinders() <= kMostTracksOf830) {
    return Unit::Abc830;
  }
  const auto track = disk.track(1, 0);
  return track && static_cast<std::size_t>(track->cell_count()) > kLongTrackCells ? Unit::Abc838 : Unit::Abc832;
}

LuxorDrives::LuxorDrives(std::optional<Unit> unit, std::vector<std::uint8_t> rom, std::int64_t clock_hz,
                         std::string preset_prefix)
    : preset_prefix_(std::move(preset_prefix)), slots_{Slot(*this, 0), Slot(*this, 1)} {
  if (unit) {
    card_ = std::make_unique<devices::Luxor5521046>(*unit, std::move(rom), clock_hz);
  }
}

void LuxorDrives::attach(SlotBay& bay) {
  for (Slot& slot : slots_) {
    bay.attach(slot);
  }
}

void LuxorDrives::check_unit(const devices::FluxDisk& disk) const {
  const Unit needed = unit_for(disk);
  if (card_ != nullptr && card_->unit() == needed) {
    return;
  }
  const char* name = needed == Unit::Abc830 ? "ABC 830" : needed == Unit::Abc832 ? "ABC 832" : "ABC 838";
  throw emu::MediaNeedsConfig(std::string("This disk is for the ") + name +
                                  " disk drives, which the machine doesn't have.",
                              preset_prefix_ + unit_name(needed));
}

// ---- the slots ----

LuxorDrives::Slot::Slot(LuxorDrives& drives, std::size_t index)
    : QueuedSlot({slot_id(index), index == 0 ? "Disk drive 0" : "Disk drive 1",
                  devices::with_flux_extensions({"img", "dsk", "td0", "imd"})}),
      drives_(drives), index_(index) {}

std::size_t LuxorDrives::Slot::add(std::vector<std::uint8_t> image, std::string name) {
  Medium medium;
  try {
    medium.disk = std::make_shared<devices::FluxDisk>(devices::load_abc_disk(image));
  } catch (const devices::DiskFormatError& error) {
    throw std::runtime_error(error.what());
  }
  medium.order = devices::abc_sector_order(image).value_or(devices::AbcSectorOrder{});
  drives_.check_unit(*medium.disk);
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  return enqueue(std::move(name), hash, std::move(medium));
}

std::optional<emu::MediaBay::Written> LuxorDrives::Slot::written(std::size_t index) const {
  if (index >= queue_.entries().size()) {
    return std::nullopt;
  }
  const auto& entry = queue_.entries()[index];
  if (!entry.value.disk->has_writes()) {
    return std::nullopt;
  }
  if (auto captured = devices::written_capture(*entry.value.disk, entry.name)) {
    return captured;
  }
  return devices::write_abc_disk(*entry.value.disk, entry.name, entry.value.order);
}

std::optional<std::vector<std::uint8_t>> LuxorDrives::Slot::merge_files(std::span<const emu::NamedFile> files) const {
  return devices::merge_flux_streams(files);
}

std::optional<bool> LuxorDrives::Slot::write_protected() const {
  const auto* entry = queue_.current_entry();
  return entry != nullptr ? std::optional<bool>(entry->value.disk->write_protected) : std::nullopt;
}

bool LuxorDrives::Slot::set_write_protected(bool on) {
  auto* entry = queue_.current_entry();
  if (entry == nullptr) {
    return false;
  }
  entry->value.disk->write_protected = on;
  return true;
}

std::string LuxorDrives::Slot::current_name() const {
  const auto* entry = queue_.current_entry();
  return entry != nullptr ? entry->name : std::string{};
}

void LuxorDrives::Slot::changed(bool /*restored*/) {
  if (drives_.card_ == nullptr) {
    return;
  }
  const auto* entry = queue_.current_entry();
  drives_.card_->drive(static_cast<int>(index_)).disk = entry != nullptr ? entry->value.disk : nullptr;
}

void LuxorDrives::Slot::sync_state(emu::StateArchive& archive) {
  archive.section("slot_" + slot_.id, 1, [&] {
    sync_queue(archive);
    for (auto& entry : queue_.entries()) {
      entry.value.disk->sync_writes(archive);
    }
  });
}

void LuxorDrives::sync_state(emu::StateArchive& archive) {
  archive.section("luxor_drives", 1, [&] {
    for (Slot& slot : slots_) {
      slot.sync_state(archive);
    }
    if (card_ != nullptr) {
      card_->sync_state(archive);
    }
  });
}

// ---- what the frontend shows ----

std::vector<emu::DriveActivity::Drive> LuxorDrives::drives() const {
  std::vector<Drive> out;
  if (card_ == nullptr) {
    return out;
  }
  const bool large = card_->unit() == Unit::Abc838;
  for (int index = 0; index < static_cast<int>(kDrives); ++index) {
    const devices::FloppyDrive& drive = card_->drive(index);
    Drive activity;
    activity.kind = "5.25inch";
    activity.motor = drive.motor_on;
    activity.disk = drive.disk != nullptr;
    activity.steps = drive.steps_taken;
    activity.step_ms = large ? kLargeStepMilliseconds : kMiniStepMilliseconds;
    out.push_back(activity);
  }
  return out;
}

emu::DiskInfo::Live LuxorDrives::disk_live(int drive) const {
  if (card_ == nullptr) {
    return {};
  }
  const devices::FloppyDrive& unit = card_->drive(drive % static_cast<int>(kDrives));
  return {unit.current_cylinder(), unit.motor_on};
}

std::optional<emu::DiskInfo::Report> LuxorDrives::disk_report(int drive) const {
  if (card_ == nullptr) {
    return std::nullopt;
  }
  const std::size_t index = static_cast<std::size_t>(drive) % kDrives;
  const devices::FluxDisk* disk = card_->drive(static_cast<int>(index)).disk.get();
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

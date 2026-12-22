// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/cbm_drive.h"

#include "common/hash.h"
#include "devices/storage/floppy/analysis/gcr_disk_info.h"

#include <cstdlib>
#include <span>
#include <stdexcept>
#include <utility>

namespace vitrine::cores {
namespace {

constexpr std::int64_t kDriveHz = 1'000'000;
constexpr int kDevice = 8;
constexpr int kStepMilliseconds = 12;
constexpr std::size_t kDosSize = 16384;
constexpr std::size_t kHalfDosSize = 8192;

} // namespace

CbmDrive::CbmDrive(std::vector<std::uint8_t> rom, std::int64_t clock_hz)
    : QueuedSlot({"drive8", "Drive 8", {"d64", "g64"}}), drive_({std::move(rom), kDevice}),
      ticks_per_cycle_(clock_hz / kDriveHz) {}

void CbmDrive::power_on(std::int64_t now) {
  catch_up(now);
  drive_.power_on();
}

void CbmDrive::reset(std::int64_t now) {
  catch_up(now);
  drive_.reset();
}

void CbmDrive::catch_up(std::int64_t now) {
  while (caught_up_ + ticks_per_cycle_ <= now) {
    caught_up_ += ticks_per_cycle_;
    drive_.tick();
  }
  steps_ += static_cast<std::uint64_t>(std::abs(drive_.take_steps()));
  if (drive_.take_bump()) {
    ++bumps_;
    ++steps_;
  }
}

void CbmDrive::sync_state(emu::StateArchive& archive) {
  archive.section("cbm_drive", 1, [&] {
    sync_queue(archive);
    for (auto& entry : queue_.entries()) {
      entry.value->sync_writes(archive);
    }
    archive.sync("caught_up", caught_up_);
    drive_.sync_state(archive);
  });
}

std::size_t CbmDrive::add(std::vector<std::uint8_t> image, std::string name) {
  if (!devices::is_g64(image) && !devices::is_d64(image)) {
    throw std::runtime_error(name + " is not a disk image the 1541 reads (D64, G64)");
  }
  std::shared_ptr<devices::GcrDisk> disk;
  try {
    disk = std::make_shared<devices::GcrDisk>(devices::load_gcr_disk(image));
  } catch (const devices::GcrFormatError& error) {
    throw std::runtime_error(error.what());
  }
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  return enqueue(std::move(name), hash, std::move(disk));
}

std::optional<emu::MediaBay::Written> CbmDrive::written(std::size_t index) const {
  if (index >= queue_.entries().size() || !queue_.entries()[index].value->dirty) {
    return std::nullopt;
  }
  const auto& entry = queue_.entries()[index];
  if (entry.name.ends_with(".g64") || entry.name.ends_with(".G64")) {
    return emu::MediaBay::Written{devices::to_g64(*entry.value), "g64"};
  }
  return emu::MediaBay::Written{devices::to_d64(*entry.value), "d64"};
}

std::optional<bool> CbmDrive::write_protected() const {
  const auto* entry = queue_.current_entry();
  return entry != nullptr ? std::optional<bool>(entry->value->write_protected) : std::nullopt;
}

bool CbmDrive::set_write_protected(bool on) {
  auto* entry = queue_.current_entry();
  if (entry == nullptr) {
    return false;
  }
  entry->value->write_protected = on;
  return true;
}

void CbmDrive::changed(bool /*restored*/) {
  const auto* entry = queue_.current_entry();
  if (entry != nullptr) {
    drive_.insert(entry->value);
  } else {
    drive_.eject();
  }
}

std::vector<emu::DriveActivity::Drive> CbmDrive::drives() const {
  Drive activity;
  activity.kind = "1541";
  activity.motor = drive_.motor();
  activity.disk = drive_.disk() != nullptr;
  activity.steps = steps_;
  activity.bumps = bumps_;
  activity.step_ms = kStepMilliseconds;
  return {activity};
}

emu::DiskInfo::Live CbmDrive::disk_live(int /*drive*/) const { return {drive_.half_track() / 2, drive_.motor()}; }

std::optional<emu::DiskInfo::Report> CbmDrive::disk_report(int /*drive*/) const {
  const devices::GcrDisk* disk = drive_.disk().get();
  if (disk == nullptr) {
    return std::nullopt;
  }
  if (disk != report_disk_ || disk->changes != report_changes_) {
    report_disk_ = disk;
    report_changes_ = disk->changes;
    const auto* entry = queue_.current_entry();
    report_ = devices::gcr_disk_report(*disk, entry != nullptr ? entry->name : std::string());
  }
  return report_;
}

std::vector<emu::FirmwareRequirement> CbmDrive::firmware(const std::string& core) {
  using Status = emu::KnownDump::Status;
  return {{core + ".1541ii",
           "Commodore 1541-II DOS ROM",
           false,
           {{"d3b78c3dbac55f5199f33f3fe0036439811f7fb3", kDosSize, "1541-II DOS 251968-03", Status::Ideal}}},
          {core + ".1541.c000",
           "Commodore 1541 DOS ROM ($C000)",
           false,
           {{"8e0547430135ba462525c224e76356bd3d430f11", kHalfDosSize, "1541 DOS 325302-01", Status::Ideal}}},
          {core + ".1541.e000",
           "Commodore 1541 DOS ROM ($E000)",
           false,
           {{"f5d60777440829e46dc91285e662ba072acd2d8b", kHalfDosSize, "1541 DOS 901229-05", Status::Ideal},
            {"03d17bd745066f1ead801c5183ac1d3af7809744", kHalfDosSize, "1541 DOS 901229-03", Status::Acceptable}}}};
}

std::optional<std::vector<std::uint8_t>> CbmDrive::find_rom(const std::string& core, const Firmware& firmware) {
  if (!firmware) {
    return std::nullopt;
  }
  if (auto rom = firmware(core + ".1541ii"); rom && rom->size() == kDosSize) {
    return rom;
  }
  auto low = firmware(core + ".1541.c000");
  const auto high = firmware(core + ".1541.e000");
  if (!low || !high || low->size() != kHalfDosSize || high->size() != kHalfDosSize) {
    return std::nullopt;
  }
  low->insert(low->end(), high->begin(), high->end());
  return low;
}

} // namespace vitrine::cores

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/x68000/disks.h"

#include "common/hash.h"
#include "cores/x68000/video.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/d88/d88.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/x68000/x68000_formats.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores::x68000 {
namespace {

constexpr int kControllerHz = 8'000'000;
constexpr std::int64_t kControllerTicks = kTicksPerSecond / kControllerHz;
// How finely the controller's time is cut: 2 us in a transfer, whose bytes are 16 us apart, 64 us otherwise.
constexpr std::int64_t kBusyStep = 16 * kControllerTicks;
constexpr std::int64_t kIdleStep = 512 * kControllerTicks;
// A hand swapping a disk.
constexpr std::int64_t kSwapTime = kTicksPerSecond / 2;

// Drive control, E94005.
constexpr int kDiskIn = 0x80;
constexpr int kEject = 0x20;
constexpr int kMotor = 0x80;

} // namespace

bool HardDiskImage::read(std::size_t piece, std::span<std::uint8_t, kPiece> data) const {
  if ((piece + 1) * kPiece > image_.size()) {
    return false;
  }
  if (const auto found = writes_.find(static_cast<std::uint32_t>(piece)); found != writes_.end()) {
    std::copy(found->second.begin(), found->second.end(), data.begin());
  } else {
    std::copy_n(image_.begin() + static_cast<std::ptrdiff_t>(piece * kPiece), kPiece, data.begin());
  }
  return true;
}

bool HardDiskImage::write(std::size_t piece, std::span<const std::uint8_t, kPiece> data) {
  if ((piece + 1) * kPiece > image_.size()) {
    return false;
  }
  std::copy(data.begin(), data.end(), writes_[static_cast<std::uint32_t>(piece)].begin());
  return true;
}

std::vector<std::uint8_t> HardDiskImage::contents() const {
  std::vector<std::uint8_t> result = image_;
  for (const auto& [piece, data] : writes_) {
    std::copy(data.begin(), data.end(), result.begin() + static_cast<std::ptrdiff_t>(piece * kPiece));
  }
  return result;
}

void HardDiskImage::read_block(std::uint32_t block, std::span<std::uint8_t, kBlock> data) {
  (void)read(block * std::size_t{2}, data.first<kPiece>());
  (void)read(block * std::size_t{2} + 1, data.last<kPiece>());
}

void HardDiskImage::write_block(std::uint32_t block, std::span<const std::uint8_t, kBlock> data) {
  (void)write(block * std::size_t{2}, data.first<kPiece>());
  (void)write(block * std::size_t{2} + 1, data.last<kPiece>());
}

void HardDiskImage::sync_writes(emu::StateArchive& archive) {
  auto count = static_cast<std::uint32_t>(writes_.size());
  archive.sync("pieces", count);
  if (archive.is_reading()) {
    writes_.clear();
    for (std::uint32_t i = 0; i < count; ++i) {
      std::uint32_t piece = 0;
      std::array<std::uint8_t, kPiece> data{};
      archive.sync("piece", piece);
      archive.sync_array("data", std::span(data));
      writes_[piece] = data;
    }
    return;
  }
  for (auto& [number, data] : writes_) {
    std::uint32_t piece = number;
    archive.sync("piece", piece);
    archive.sync_array("data", std::span(data));
  }
}

Disks::Disks(bool scsi)
    : units_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy2Hd),
             devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy2Hd)} {
  const std::vector<std::string> kFloppyTypes{"dim", "xdf", "hdm", "2hd", "d88", "88d"};
  slots_.push_back({"drive_0", "Drive 0", kFloppyTypes});
  slots_.push_back({"drive_1", "Drive 1", kFloppyTypes});
  slots_.push_back({"hard_disk", "Hard disk", {scsi ? "hds" : "hdf"}});
  controller_.clock_8mhz = true;
  controller_.upd72065 = true;
  for (std::size_t i = 0; i < units_.size(); ++i) {
    controller_.drives[i] = &units_[i];
  }
  controller_.configure_timing(kControllerHz);
}

void Disks::reset(std::int64_t time) {
  time_ = time;
  next_event_ = time;
  control_ = 0;
  select_ = 0;
  changed_ = false;
  for (devices::FloppyDrive& unit : units_) {
    unit.motor_on = false;
  }
  controller_.ready_tied = false;
  controller_.reset();
}

void Disks::run_to(std::int64_t time) {
  const std::int64_t clocks = (time - time_) / kControllerTicks;
  if (clocks > 0) {
    controller_.clock(static_cast<int>(clocks));
    time_ += clocks * kControllerTicks;
  }
  for (std::size_t drive = 0; drive < kFloppyDrives; ++drive) {
    if (time >= arrival_[drive]) {
      load(drive);
    }
  }
  next_event_ = time_ + (controller_.active() ? kBusyStep : kIdleStep);
}

std::uint8_t Disks::drive_status() const {
  std::uint8_t status = 0;
  for (std::size_t drive = 0; drive < kFloppyDrives; ++drive) {
    if ((control_ >> drive & 1) != 0 && units_[drive].disk) {
      status |= kDiskIn;
    }
  }
  return status;
}

void Disks::write_drive_control(std::uint8_t value) {
  // Each drive takes the upper bits when its own bit falls.
  const int falling = control_ & ~value & 15;
  control_ = value;
  for (std::size_t drive = 0; drive < kFloppyDrives; ++drive) {
    if ((falling >> drive & 1) != 0 && (value & kEject) != 0 && units_[drive].disk) {
      select(drive, std::nullopt);
    }
  }
}

void Disks::write_drive_select(std::uint8_t value) {
  select_ = value;
  for (devices::FloppyDrive& unit : units_) {
    unit.motor_on = (value & kMotor) != 0;
  }
}

bool Disks::take_disk_change() {
  const bool changed = changed_;
  changed_ = false;
  return changed;
}

HardDiskImage* Disks::hard_disk() {
  const auto* entry = hard_disks_.current_entry();
  return entry != nullptr ? entry->value.get() : nullptr;
}

bool Disks::light_on() const {
  return units_[0].motor_on && (units_[0].disk != nullptr || units_[1].disk != nullptr);
}

std::span<const emu::MediaSlot> Disks::slots() const { return slots_; }

std::size_t Disks::add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) {
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  if (slot == kHardDiskSlot) {
    if (image.empty() || image.size() % HardDiskImage::kPiece != 0) {
      throw std::runtime_error("A hard disk image is a whole number of 256-byte blocks.");
    }
    const auto index = hard_disks_.add(std::move(name), hash, std::make_shared<HardDiskImage>(std::move(image)));
    if (!hard_disks_.current()) {
      select(slot, index);
    }
    return index;
  }
  auto floppy = std::make_shared<Floppy>();
  if (devices::is_dim(image)) {
    floppy->disk = devices::flux_from_dim(image);
    floppy->format = Format::Dim;
    floppy->extension = "dim";
    floppy->header = std::move(image);
  } else if (devices::is_d88(image)) {
    const devices::FluxDisk tracks = devices::flux_from_d88(image);
    floppy->disk = devices::with_full_2hd_tracks(tracks);
    floppy->format = Format::D88;
    floppy->extension = "d88";
  } else {
    floppy->disk = devices::flux_from_xdf(image);
    const auto dot = name.find_last_of('.');
    std::string extension = dot == std::string::npos ? "xdf" : name.substr(dot + 1);
    std::ranges::transform(extension, extension.begin(),
                           [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    floppy->extension = extension == "hdm" || extension == "2hd" ? extension : "xdf";
  }
  auto& queue = floppies_.at(slot);
  const auto index = queue.add(std::move(name), hash, std::move(floppy));
  if (!queue.current()) {
    select(slot, index);
  }
  return index;
}

void Disks::load(std::size_t drive) {
  arrival_[drive] = INT64_MAX;
  const auto* entry = floppies_[drive].current_entry();
  units_[drive].disk =
      entry != nullptr ? std::shared_ptr<devices::FluxDisk>(entry->value, &entry->value->disk) : nullptr;
  changed_ = true;
}

void Disks::select(std::size_t slot, std::optional<std::size_t> index) {
  if (slot == kHardDiskSlot) {
    hard_disks_.set_current(index);
    return;
  }
  auto& queue = floppies_.at(slot);
  const bool swap = units_[slot].disk != nullptr && index.has_value();
  queue.set_current(index);
  if (swap) {
    // Out first, so the machine sees the change.
    units_[slot].disk = nullptr;
    changed_ = true;
    arrival_[slot] = time_ + kSwapTime;
  } else {
    load(slot);
  }
}

void Disks::remove(std::size_t slot, std::size_t index) {
  if (current(slot) == index) {
    select(slot, std::nullopt);
  }
  if (slot == kHardDiskSlot) {
    hard_disks_.remove(index);
  } else {
    floppies_.at(slot).remove(index);
  }
}

std::vector<std::string> Disks::queue(std::size_t slot) const {
  return slot == kHardDiskSlot ? hard_disks_.names() : floppies_.at(slot).names();
}

std::optional<std::size_t> Disks::current(std::size_t slot) const {
  return slot == kHardDiskSlot ? hard_disks_.current() : floppies_.at(slot).current();
}

std::optional<bool> Disks::write_protected(std::size_t slot) const {
  if (slot >= kFloppyDrives || floppies_[slot].current_entry() == nullptr) {
    return std::nullopt;
  }
  return floppies_[slot].current_entry()->value->disk.write_protected;
}

bool Disks::set_write_protected(std::size_t slot, bool on) {
  if (slot >= kFloppyDrives || floppies_[slot].current_entry() == nullptr) {
    return false;
  }
  floppies_[slot].current_entry()->value->disk.write_protected = on;
  return true;
}

std::optional<Disks::Written> Disks::written(std::size_t slot, std::size_t index) const {
  if (slot == kHardDiskSlot) {
    if (index < hard_disks_.size() && hard_disks_.entries()[index].value->has_writes()) {
      return Written{hard_disks_.entries()[index].value->contents(), slots_[kHardDiskSlot].extensions.front()};
    }
    return std::nullopt;
  }
  const auto& queue = floppies_.at(slot);
  if (index >= queue.size() || !queue.entries()[index].value->disk.has_writes()) {
    return std::nullopt;
  }
  const Floppy& floppy = *queue.entries()[index].value;
  const auto d88 = [&](bool converted, std::string note) {
    auto image = devices::d88_from_flux(floppy.disk);
    image[0x1B] = 0x20; // 2HD
    return Written{std::move(image), converted ? "d88" : floppy.extension, converted, std::move(note)};
  };
  if (floppy.format == Format::D88) {
    return d88(false, {});
  }
  // the others hold only the standard layout: a disk with anything else on it is saved as a D88
  const bool dim = floppy.format == Format::Dim;
  auto image = dim ? devices::dim_from_flux(floppy.disk, floppy.header) : devices::xdf_from_flux(floppy.disk);
  bool held = false;
  try {
    held = devices::holds_the_disk(dim ? devices::flux_from_dim(image) : devices::flux_from_xdf(image), floppy.disk);
  } catch (const std::exception&) {
    // not even an image its own reader takes
  }
  if (!held) {
    return d88(true, std::string("saved as a D88: it has sectors a ") + (dim ? "DIM" : "XDF") + " file can't hold");
  }
  return Written{std::move(image), floppy.extension};
}

std::vector<emu::DriveActivity::Drive> Disks::drives() const {
  std::vector<DriveActivity::Drive> result;
  for (const devices::FloppyDrive& unit : units_) {
    result.push_back({"5.25inch", unit.motor_on && unit.disk != nullptr, unit.disk != nullptr, unit.steps_taken, 3});
  }
  return result;
}

emu::DiskInfo::Live Disks::disk_live(int drive) const {
  const devices::FloppyDrive& unit = units_.at(static_cast<std::size_t>(drive));
  return {unit.current_cylinder(), unit.motor_on};
}

std::optional<emu::DiskInfo::Report> Disks::disk_report(int drive) const {
  const auto index = static_cast<std::size_t>(drive);
  const devices::FluxDisk* disk = units_.at(index).disk.get();
  if (disk == nullptr) {
    return std::nullopt;
  }
  Reported& last = reported_[index];
  if (last.disk != disk || last.changes != disk->changes()) {
    const auto* entry = floppies_[index].current_entry();
    last = {disk, disk->changes(),
            devices::disk_info_report(devices::analyse_disk(*disk), entry != nullptr ? entry->name : std::string{})};
  }
  return last.report;
}

void Disks::sync_state(emu::StateArchive& archive) {
  archive.section("disks", 1, [&] {
    archive.sync("time", time_);
    archive.sync("next_event", next_event_);
    archive.sync_array("arrival", std::span(arrival_));
    archive.sync("control", control_);
    archive.sync("select", select_);
    archive.sync("changed", changed_);
    for (std::size_t drive = 0; drive < kFloppyDrives; ++drive) {
      auto& queue = floppies_[drive];
      queue.sync_state(archive, drive == 0 ? "Drive 0" : "Drive 1");
      for (auto& entry : queue.entries()) {
        entry.value->disk.sync_writes(archive);
        archive.sync("protected", entry.value->disk.write_protected);
      }
      if (archive.is_reading()) {
        const auto* entry = queue.current_entry();
        const bool in = entry != nullptr && arrival_[drive] == INT64_MAX;
        units_[drive].disk = in ? std::shared_ptr<devices::FluxDisk>(entry->value, &entry->value->disk) : nullptr;
      }
      units_[drive].sync_state(archive);
    }
    hard_disks_.sync_state(archive, "Hard disk");
    for (auto& entry : hard_disks_.entries()) {
      entry.value->sync_writes(archive);
    }
    archive.sync("ready_tied", controller_.ready_tied);
    controller_.sync_state(archive);
  });
}

} // namespace vitrine::cores::x68000

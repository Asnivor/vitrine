// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright 2020 Soji Yamakawa (CaptainYS, http://www.ysflight.com)
// Derived from: Tsugaru @ 778cfd6898
//               src/towns/fdc/fdc.cpp and src/diskdrive/diskdrive.cpp (the floppy interface's registers)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/fmtowns/disks.h"

#include "common/hash.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/optical/cd_image/cd_bundle.h"

#include <algorithm>
#include <bit>
#include <stdexcept>
#include <string_view>

namespace vitrine::cores::fmtowns {
namespace {

using devices::Pc98Density;

constexpr int kControllerHz = 2'000'000;
constexpr std::int64_t kControllerTicks = kTicksPerSecond / kControllerHz;
// How finely the controller's time is cut: a high-density disk's bytes are 16 us apart.
constexpr std::int64_t kBusyStep = 8 * kControllerTicks;
constexpr std::int64_t kIdleStep = 10 * kMillisecond;
// A hand swapping a disk.
constexpr std::int64_t kSwapTime = kTicksPerSecond / 2;

// Port 208h.
constexpr int kDoubleDensity = 0x02;
constexpr int kSide = 0x04;
constexpr int kMotor = 0x10;
constexpr int kFastClock = 0x20;
// Port 20Ch.
constexpr int kHighSpeed = 0x40;
constexpr int kModeB = 0x80;

std::string extension_of(const std::string& name) {
  const auto dot = name.find_last_of('.');
  std::string extension = dot == std::string::npos ? std::string{} : name.substr(dot + 1);
  std::ranges::transform(extension, extension.begin(),
                         [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
  return extension;
}

} // namespace

Disks::Disks(const Options& options, CdDrive& cd)
    : options_(options), cd_(cd), units_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy2Hd),
                                         devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy2Hd)} {
  slots_.push_back({"cd", "CD", {"chd", "cue", "iso"}});
  const std::vector<std::string> kTypes =
      devices::with_flux_extensions({"d77", "d88", "hdm", "xdf", "bin", "img", "ima", "2hd", "fdi"});
  for (int drive = 0; drive < options.floppy_drives; ++drive) {
    slots_.push_back({drive == 0 ? "drive_0" : "drive_1", drive == 0 ? "Drive 0" : "Drive 1", kTypes});
    controller_.drives[static_cast<std::size_t>(drive)] = &units_[static_cast<std::size_t>(drive)];
  }
  if (options.hard_disk) {
    slots_.push_back({"hard_disk", "Hard disk", {"hds", "hdd", "h0", "hda", "raw"}});
  }
  controller_.paced_reads = true;
  controller_.configure_timing(kControllerHz);
}

void Disks::reset(std::int64_t time) {
  time_ = time;
  next_event_ = time;
  next_byte_ = time;
  control_ = 0;
  select_ = 0;
  high_speed_ = false;
  mode_b_ = false;
  controller_.reset();
  update_drive();
}

int Disks::selected() const { return (select_ & 15) == 0 ? 0 : std::countr_zero(static_cast<unsigned>(select_ & 15)); }

Pc98Density Disks::density() const {
  return !high_speed_ ? Pc98Density::k2Dd : mode_b_ && options_.three_mode ? Pc98Density::k1440 : Pc98Density::k2Hd;
}

std::int64_t Disks::byte_time() const {
  return (high_speed_ ? 16 : 32) * kMicrosecond * ((control_ & kDoubleDensity) != 0 ? 1 : 2);
}

void Disks::update_drive() {
  const auto drive = static_cast<std::size_t>(selected());
  controller_.set_system(static_cast<int>(drive), (control_ & kSide) != 0 ? 1 : 0, (control_ & kDoubleDensity) != 0);
  controller_.set_rates((control_ & kFastClock) != 0, high_speed_);
  const Pc98Density wanted = density();
  devices::FloppyDriveProfile profile = devices::FloppyDriveProfile::kFloppy2Hd;
  if (wanted != Pc98Density::k2Hd) {
    profile.rpm = 300;
  }
  for (devices::FloppyDrive& unit : units_) {
    unit.motor_on = (control_ & kMotor) != 0;
    if (unit.profile().rpm != profile.rpm) {
      unit.set_profile(profile);
    }
  }
  const auto* entry = drive < units_.size() ? floppies_[drive].current_entry() : nullptr;
  controller_.unreadable = entry != nullptr && entry->value->image.density != wanted;
}

void Disks::run_to(std::int64_t time) {
  const std::int64_t clocks = (time - time_) / kControllerTicks;
  if (clocks > 0) {
    controller_.clock(static_cast<int>(clocks));
    time_ += clocks * kControllerTicks;
  }
  for (std::size_t drive = 0; drive < units_.size(); ++drive) {
    if (time >= arrival_[drive]) {
      load(drive);
    }
  }
  if (time >= cd_arrival_) {
    cd_arrival_ = INT64_MAX;
    const auto* entry = discs_.current_entry();
    cd_.insert(entry != nullptr ? entry->value : nullptr);
  }
  next_event_ = time_ + (controller_.active() ? kBusyStep : kIdleStep);
}

std::uint8_t Disks::dma_read() {
  next_byte_ = time_ + byte_time() * 3 / 4; // the bytes it paces itself come at the full time
  return controller_.read_data();
}

void Disks::dma_write(std::uint8_t value) {
  next_byte_ = time_ + byte_time();
  controller_.write_data(value);
}

std::uint8_t Disks::read(int port, std::int64_t time) {
  run_to(time);
  const auto drive = static_cast<std::size_t>(selected());
  const bool fitted = drive < static_cast<std::size_t>(options_.floppy_drives);
  switch (port) {
  case 0x200:
    return controller_.read_status();
  case 0x202:
    return controller_.read_track();
  case 0x204:
    return controller_.read_sector();
  case 0x206:
    return controller_.read_data();
  case 0x208: {
    int value = (fitted && !changed_[drive] ? 0 : 0x01) | (fitted && units_[drive].ready() ? 0x02 : 0);
    if (options_.three_mode) {
      value |= 0x0C;
    }
    return static_cast<std::uint8_t>(value | (options_.floppy_drives == 2 ? 0x80 : 0));
  }
  case 0x20D:
    return 0x7F;
  case 0x20E:
    return 0x01;
  default:
    return 0xFF;
  }
}

void Disks::write(int port, std::uint8_t value, std::int64_t time) {
  run_to(time);
  const auto drive = static_cast<std::size_t>(selected());
  switch (port) {
  case 0x200:
    // The disk-change flag goes when a command comes, by what the disk BIOS reads.
    if (drive < units_.size() && units_[drive].disk != nullptr) {
      changed_[drive] = false;
    }
    if ((value & 0xF0) == 0xF0 && value != 0xFE && drive < units_.size()) {
      // Write Track makes the disk whatever density is set. (The ROM writes FEh at the start, with no disk ready.)
      if (auto* entry = floppies_[drive].current_entry()) {
        entry->value->image.density = density();
        update_drive();
      }
    }
    next_byte_ = time;
    controller_.write_command(value);
    break;
  case 0x202:
    controller_.write_track(value);
    break;
  case 0x204:
    controller_.write_sector(value);
    break;
  case 0x206:
    controller_.write_data(value);
    break;
  case 0x208:
    control_ = value;
    update_drive();
    break;
  case 0x20C:
    if ((select_ & 15) == 0 && (value & 15) != 0) {
      high_speed_ = (value & kHighSpeed) != 0;
      mode_b_ = (value & kModeB) != 0;
    }
    select_ = value;
    update_drive();
    break;
  default:
    break;
  }
  run_to(time);
}

HardDiskImage* Disks::hard_disk() {
  auto* entry = hard_disks_.current_entry();
  return entry != nullptr ? entry->value.get() : nullptr;
}

bool Disks::light_on() const {
  return cd_.active(time_) || time_ < hard_disk_until_ ||
         std::ranges::any_of(units_, [](const devices::FloppyDrive& unit) { return unit.ready(); });
}

// ---- media ----

std::size_t Disks::add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) {
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  std::size_t index = 0;
  if (slot == kCdSlot) {
    index = discs_.add(std::move(name), hash, devices::optical::cd_from_image(image));
  } else if (const std::size_t drive = floppy_of(slot); drive != kNone) {
    auto floppy = std::make_shared<Floppy>();
    floppy->extension = extension_of(name);
    try {
      floppy->image = devices::read_pc98_disk(image, floppy->extension); // the PC-98's formats are the FM Towns's
    } catch (const std::runtime_error& error) {
      if (std::string_view(error.what()).find("PC-98") == std::string_view::npos) {
        throw;
      }
      throw std::runtime_error("This isn't an FM Towns disk image that Vitrine knows (D88, D77, HDM, XDF and other "
                               "sector images, FDI, flux).");
    }
    index = floppies_[drive].add(std::move(name), hash, std::move(floppy));
  } else {
    index = hard_disks_.add(std::move(name), hash, std::make_shared<HardDiskImage>(std::move(image)));
  }
  if (!current(slot)) {
    select(slot, index);
  }
  return index;
}

std::optional<std::size_t> Disks::add_file(std::size_t slot, const std::filesystem::path& path, std::string name,
                                           std::uint64_t identity) {
  if (slot == kCdSlot) {
    // Nothing is written to a disc, so it is read whole.
    const std::uint64_t size = std::filesystem::file_size(path);
    std::vector<std::uint8_t> image(static_cast<std::size_t>(size));
    std::ifstream file(path, std::ios::binary);
    file.read(reinterpret_cast<char*>(image.data()), static_cast<std::streamsize>(size));
    if (!file) {
      throw std::runtime_error("The CD image can't be read.");
    }
    const auto index = discs_.add(std::move(name), identity, devices::optical::cd_from_image(image));
    if (!discs_.current()) {
      select(slot, index);
    }
    return index;
  }
  if (floppy_of(slot) != kNone) {
    return std::nullopt;
  }
  const auto index = hard_disks_.add(std::move(name), identity, std::make_shared<HardDiskImage>(path));
  if (!hard_disks_.current()) {
    hard_disks_.set_current(index);
  }
  return index;
}

const HardDiskImage* Disks::streamed(std::size_t slot) const {
  const auto* entry = slot != kCdSlot && floppy_of(slot) == kNone ? hard_disks_.current_entry() : nullptr;
  return entry != nullptr && entry->value->store().from_file() ? entry->value.get() : nullptr;
}

std::optional<std::uint64_t> Disks::file_writes(std::size_t slot) const {
  const HardDiskImage* image = streamed(slot);
  return image != nullptr ? std::optional(image->store().writes()) : std::nullopt;
}

void Disks::file_parts(std::size_t slot,
                       const std::function<void(std::uint64_t, std::span<const std::uint8_t>)>& take) const {
  if (const HardDiskImage* image = streamed(slot)) {
    image->store().each_written(take);
  }
}

void Disks::write_file_part(std::size_t slot, std::uint64_t offset, std::span<const std::uint8_t> bytes) {
  if (streamed(slot) != nullptr) {
    hard_disks_.current_entry()->value->store().write(offset, bytes);
  }
}

std::optional<std::vector<std::uint8_t>> Disks::merge_files(std::size_t slot,
                                                            std::span<const emu::NamedFile> files) const {
  if (floppy_of(slot) != kNone) {
    return devices::merge_flux_streams(files);
  }
  return slot == kCdSlot ? devices::optical::cd_bundle_from_files(files) : std::nullopt;
}

void Disks::load(std::size_t drive) {
  arrival_[drive] = INT64_MAX;
  const auto* entry = floppies_[drive].current_entry();
  units_[drive].disk = entry != nullptr ? flux(entry->value) : nullptr;
  // A disk that was in when the power came on isn't a new one.
  changed_[drive] = time_ != 0 || entry == nullptr;
  update_drive();
}

void Disks::select(std::size_t slot, std::optional<std::size_t> index) {
  if (slot == kCdSlot) {
    const bool swap = discs_.current().has_value() && index.has_value();
    discs_.set_current(index);
    const auto* entry = discs_.current_entry();
    cd_.insert(swap || entry == nullptr ? nullptr : entry->value);
    cd_arrival_ = swap ? time_ + kSwapTime : INT64_MAX;
  } else if (const std::size_t drive = floppy_of(slot); drive != kNone) {
    const bool swap = units_[drive].disk != nullptr && index.has_value();
    floppies_[drive].set_current(index);
    if (swap) {
      // Out first, so the machine sees the change.
      units_[drive].disk = nullptr;
      changed_[drive] = true;
      arrival_[drive] = time_ + kSwapTime;
    } else {
      load(drive);
    }
  } else {
    hard_disks_.set_current(index);
  }
}

void Disks::remove(std::size_t slot, std::size_t index) {
  if (current(slot) == index) {
    select(slot, std::nullopt);
  }
  with_queue(*this, slot, [&](auto& queue) { queue.remove(index); });
}

std::vector<std::string> Disks::queue(std::size_t slot) const {
  return with_queue(*this, slot, [](const auto& queue) { return queue.names(); });
}

std::optional<std::size_t> Disks::current(std::size_t slot) const {
  return with_queue(*this, slot, [](const auto& queue) { return queue.current(); });
}

std::optional<bool> Disks::write_protected(std::size_t slot) const {
  const std::size_t drive = floppy_of(slot);
  if (drive == kNone || floppies_[drive].current_entry() == nullptr) {
    return std::nullopt;
  }
  return floppies_[drive].current_entry()->value->image.disk.write_protected;
}

bool Disks::set_write_protected(std::size_t slot, bool on) {
  const std::size_t drive = floppy_of(slot);
  if (drive == kNone || floppies_[drive].current_entry() == nullptr) {
    return false;
  }
  floppies_[drive].current_entry()->value->image.disk.write_protected = on;
  return true;
}

std::optional<Disks::Written> Disks::written(std::size_t slot, std::size_t index) const {
  if (slot == kCdSlot) {
    return std::nullopt;
  }
  if (const std::size_t drive = floppy_of(slot); drive != kNone) {
    return written_floppy(drive, index);
  }
  if (index >= hard_disks_.size() || hard_disks_.entries()[index].value->store().from_file() ||
      !hard_disks_.entries()[index].value->store().has_writes()) {
    return std::nullopt;
  }
  return Written{hard_disks_.entries()[index].value->store().contents(),
                 extension_of(hard_disks_.entries()[index].name)};
}

std::optional<Disks::Written> Disks::written_floppy(std::size_t drive, std::size_t index) const {
  const auto& queue = floppies_[drive];
  if (index >= queue.size() || !queue.entries()[index].value->image.disk.has_writes()) {
    return std::nullopt;
  }
  const Floppy& floppy = *queue.entries()[index].value;
  const devices::Pc98Disk& image = floppy.image;
  if (auto captured = devices::written_capture(image.disk, queue.entries()[index].name)) {
    return captured;
  }
  if (image.format != devices::Pc98Disk::Format::Other) {
    // These hold only the layout they came with: a disk that has been formatted another way is saved as a D88.
    auto sectors = devices::pc98_sectors_from_flux(image);
    if (devices::holds_the_disk(devices::read_pc98_disk(sectors, floppy.extension).disk, image.disk)) {
      return Written{std::move(sectors), floppy.extension};
    }
  }
  const bool converted = floppy.extension != "d88" && floppy.extension != "d77";
  auto written = devices::checked_disk(
      image.disk, devices::pc98_d88_from_flux(image.disk, image.density), converted ? "d88" : floppy.extension,
      [](std::span<const std::uint8_t> bytes) { return devices::read_pc98_disk(bytes, "d88").disk; });
  Written result{std::move(written.image), std::move(written.extension), converted || written.converted,
                 std::move(written.note)};
  if (converted && result.note.empty()) {
    result.note = "saved as a D88: Vitrine doesn't write " + floppy.extension + " files with this disk's sectors";
  }
  return result;
}

std::vector<emu::DriveActivity::Drive> Disks::drives() const {
  std::vector<DriveActivity::Drive> result;
  for (int drive = 0; drive < options_.floppy_drives; ++drive) {
    const devices::FloppyDrive& unit = units_[static_cast<std::size_t>(drive)];
    result.push_back({"3.5inch", unit.motor_on && unit.disk != nullptr, unit.disk != nullptr, unit.steps_taken, 3});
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
    archive.sync("next_byte", next_byte_);
    archive.sync("hard_disk_until", hard_disk_until_);
    archive.sync_array("arrival", std::span(arrival_));
    archive.sync("cd_arrival", cd_arrival_);
    archive.sync_array("changed", std::span(changed_));
    archive.sync("control", control_);
    archive.sync("select", select_);
    archive.sync("high_speed", high_speed_);
    archive.sync("mode_b", mode_b_);
    for (std::size_t drive = 0; drive < units_.size(); ++drive) {
      auto& queue = floppies_[drive];
      queue.sync_state(archive, drive == 0 ? "Drive 0" : "Drive 1");
      for (auto& entry : queue.entries()) {
        entry.value->image.disk.sync_writes(archive);
        archive.sync("density", entry.value->image.density);
        archive.sync("protected", entry.value->image.disk.write_protected);
      }
      if (archive.is_reading()) {
        const auto* entry = queue.current_entry();
        const bool in = entry != nullptr && arrival_[drive] == INT64_MAX;
        units_[drive].disk = in ? flux(entry->value) : nullptr;
      }
    }
    discs_.sync_state(archive, "CD");
    if (archive.is_reading()) {
      const auto* entry = discs_.current_entry();
      cd_.set_disc(entry != nullptr && cd_arrival_ == INT64_MAX ? entry->value : nullptr);
    }
    hard_disks_.sync_state(archive, "Hard disk");
    for (auto& entry : hard_disks_.entries()) {
      entry.value->store().sync_writes(archive);
    }
    // The drives' speed goes by the ports, and their own states follow it.
    if (archive.is_reading()) {
      update_drive();
    }
    for (devices::FloppyDrive& unit : units_) {
      unit.sync_state(archive);
    }
    controller_.sync_state(archive);
    if (archive.is_reading()) {
      controller_.unreadable = false;
      const auto drive = static_cast<std::size_t>(selected());
      const auto* entry = drive < units_.size() ? floppies_[drive].current_entry() : nullptr;
      controller_.unreadable = entry != nullptr && entry->value->image.density != density();
    }
  });
}

} // namespace vitrine::cores::fmtowns

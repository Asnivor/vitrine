// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/disks.h"

#include "common/hash.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores::ibmpc {
namespace {

constexpr int kControllerHz = 4'772'727;
constexpr std::int64_t kControllerTicks = 5280;
// How finely the controller's time is cut: 3 us while it works on a command, whose bytes are 32 us apart or 16.
constexpr std::int64_t kBusyStep = 16 * kControllerTicks;
constexpr std::int64_t kIdleStep = 512 * kControllerTicks;
// A hand swapping a disk.
constexpr std::int64_t kSwapTime = kTicksPerSecond / 2;

// The digital output register.
constexpr int kRunning = 0x04; // low holds the controller in reset
constexpr int kFirstMotor = 0x10;
// The PCjr's.
constexpr int kJrMotor = 0x01;
constexpr int kJrRunning = 0x80;

devices::FloppyDriveProfile profile(Disks::DriveType type) {
  switch (type) {
  case Disks::DriveType::k720K:
  case Disks::DriveType::k1440K:
    return devices::FloppyDriveProfile::kFloppy35;
  case Disks::DriveType::k1200K:
    return devices::FloppyDriveProfile::kFloppy2Hd;
  default:
    return devices::FloppyDriveProfile::kFloppy525Pc360;
  }
}

} // namespace

Disks::DriveType Disks::drive_type(std::string_view name) {
  return name == "360"    ? DriveType::k360K
         : name == "720"  ? DriveType::k720K
         : name == "1200" ? DriveType::k1200K
         : name == "1440" ? DriveType::k1440K
                          : DriveType::kNone;
}

Disks::Disks(const Config& config)
    : pcjr_(config.pcjr), at_(config.at), change_line_(config.at || config.change_line), types_(config.drives) {
  static const std::vector<std::string> kFloppyFiles =
      devices::with_flux_extensions({"img", "ima", "dsk", "360", "vfd", "flp", "imd", "td0", "fdi"});
  static const std::vector<std::string> kHardDiskFiles{"hdd", "hdi", "vhd", "chd", "img"};
  static constexpr std::array<const char*, kFloppyDrives> kFloppyIds{"drive_a", "drive_b"};
  static constexpr std::array<const char*, kFloppyDrives> kFloppyNames{"Drive A", "Drive B"};
  static constexpr std::array<const char*, kHardDisks> kHardDiskIds{"hard_disk", "hard_disk_2"};
  static constexpr std::array<const char*, kHardDisks> kHardDiskNames{"Hard disk", "Second hard disk"};
  controller_.host = this;
  controller_.ready_tied = true;
  controller_.ready_all_units = true;
  controller_.ready_changes_share_irq = true;
  controller_.waits_for_disk = true;
  controller_.data_rate_kbps = 250;
  controller_.nested_ids = true;
  // Lemmings' protection reads six bytes in each of two fluxless areas and wants at least 84 of the 96 bits
  // to be 1, so a PC's drive gives a pulse in nearly every cell there. The share itself is ours.
  controller_.weak_rng.set_ones_of_16(15);
  for (std::size_t i = 0; i < kFloppyDrives && types_[i] != DriveType::kNone; ++i) {
    units_[i].set_profile(profile(types_[i]));
    units_[i].configure_timing(kControllerHz);
    slots_.push_back({kFloppyIds[i], kFloppyNames[i], kFloppyFiles});
    ++floppy_drives_;
  }
  for (std::size_t i = 0; i < static_cast<std::size_t>(config.hard_disks); ++i) {
    slots_.push_back({kHardDiskIds[i], kHardDiskNames[i], kHardDiskFiles});
  }
  if (config.cdrom) {
    disc_slot_ = slots_.size();
    slots_.push_back({"cdrom", "CD-ROM", {"iso", "cue", "chd"}});
  }
  if (config.cassette != nullptr) {
    cassette_.emplace(slots_.size(), *config.cassette);
    slots_.push_back({"cassette", "Cassette", {"wav", "csw", "tzx"}});
  }
  first_cartridge_ = slots_.size();
  if (pcjr_) {
    slots_.push_back({"cartridge", "Cartridge", {"jrc", "bin", "rom"}});
    slots_.push_back({"cartridge_2", "Second cartridge", {"jrc", "bin", "rom"}});
  }
  controller_.configure_timing(kControllerHz);
}

void Disks::reset(std::int64_t time) {
  time_ = time;
  next_event_ = time;
  write_output(0);
  if (cassette_) {
    cassette_->reset();
  }
  controller_.reset();
  interrupt_ = false;
  data_request_ = false;
}

void Disks::run_to(std::int64_t time) {
  const std::int64_t clocks = (time - time_) / kControllerTicks;
  if (clocks > 0) {
    controller_.clock(static_cast<int>(clocks));
    for (devices::FloppyDrive& unit : units_) {
      if (&unit != controller_.drives[0]) {
        unit.clock(static_cast<int>(clocks));
      }
    }
    time_ += clocks * kControllerTicks;
  }
  for (std::size_t drive = 0; drive < kFloppyDrives; ++drive) {
    if (time >= arrival_[drive]) {
      load(drive);
    }
  }
  for (std::size_t drive = 0; drive < kFloppyDrives; ++drive) {
    if (units_[drive].current_cylinder() != changed_at_[drive]) {
      changed_at_[drive] = units_[drive].current_cylinder();
      changed_[drive] = changed_[drive] && !units_[drive].disk;
    }
  }
  next_event_ = time_ + (controller_.active() ? kBusyStep : kIdleStep);
}

// ---- ports ----

std::uint8_t Disks::read_port(int port, std::int64_t time) {
  run_to(time);
  switch (port) {
  case 4:
    return controller_.read_status();
  case 5:
    return controller_.read_data();
  case 7: {
    if (!change_line_) {
      return 0xFF;
    }
    // A drive of 40 tracks has no such line. The fixed disk's adapter gives the other bits.
    const std::size_t drive = output_ & 3;
    if (drive >= static_cast<std::size_t>(floppy_drives_) || !units_[drive].motor_on ||
        types_[drive] == DriveType::k360K) {
      return 0x7F;
    }
    return changed_[drive] ? 0xFF : 0x7F;
  }
  case 1:
    return at_ ? 0x50 : 0xFF; // IBM's combined adapter, which the BIOS looks for
  default:
    return 0xFF;
  }
}

std::uint8_t Disks::peek_port(int) const { return 0xFF; }

void Disks::write_port(int port, std::uint8_t value, std::int64_t time) {
  run_to(time);
  if (port == 2) {
    if (pcjr_) {
      value = static_cast<std::uint8_t>(((value & kJrMotor) != 0 ? kFirstMotor : 0) |
                                        ((value & kJrRunning) != 0 ? kRunning : 0));
    }
    const bool held = (output_ & kRunning) == 0;
    write_output(value);
    if (held && (value & kRunning) != 0) {
      controller_.reset();
    }
  } else if (port == 5) {
    controller_.write_data(value);
  } else if (port == 7 && at_) {
    set_rate(value);
  }
  run_to(time);
}

void Disks::set_rate(std::uint8_t value) {
  constexpr std::array<int, 4> kRates{500, 300, 250, 1000};
  controller_.data_rate_kbps = kRates[value & 3];
}

// The register selects the drive, and only one whose motor it runs; the controller's own unit number goes nowhere.
void Disks::write_output(std::uint8_t value) {
  output_ = value;
  for (std::size_t drive = 0; drive < kFloppyDrives; ++drive) {
    units_[drive].motor_on = (value & (kFirstMotor << drive)) != 0;
  }
  const std::size_t selected = value & 3;
  const bool present = selected < static_cast<std::size_t>(floppy_drives_) && units_[selected].motor_on;
  controller_.drives.fill(present ? &units_[selected] : nullptr);
}

// ---- media ----

devices::DiskImage* Disks::hard_disk(std::size_t index) const {
  const auto* entry = hard_disks_[index].current_entry();
  return entry != nullptr ? entry->value.get() : nullptr;
}

bool Disks::take_hard_disk_change() {
  const bool changed = hard_disk_changed_;
  hard_disk_changed_ = false;
  return changed;
}

const devices::optical::CdImage* Disks::disc() const {
  const auto* entry = discs_.current_entry();
  return entry != nullptr ? entry->value.get() : nullptr;
}

bool Disks::take_disc_change() {
  const bool changed = disc_changed_;
  disc_changed_ = false;
  return changed;
}

// A cue sheet with its tracks' files, or a flux dump's files, one for each track.
std::optional<std::vector<std::uint8_t>> Disks::merge_files(std::size_t slot,
                                                            std::span<const emu::NamedFile> files) const {
  if (is_floppy(slot)) {
    return devices::merge_flux_streams(files);
  }
  return is_disc(slot) ? devices::optical::cd_bundle_from_files(files) : std::nullopt;
}

const devices::JrCartridge* Disks::cartridge(std::size_t index) const {
  const auto* entry = cartridges_[index].current_entry();
  return entry != nullptr ? entry->value.get() : nullptr;
}

bool Disks::take_cartridge_change() {
  const bool changed = cartridge_changed_;
  cartridge_changed_ = false;
  return changed;
}

bool Disks::light_on() const {
  return hard_disk_busy_ ||
         std::ranges::any_of(units_, [](const devices::FloppyDrive& unit) { return unit.motor_on && unit.disk; });
}

std::size_t Disks::add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) {
  if (is_cassette(slot)) {
    return cassette_->add(image, std::move(name));
  }
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  std::size_t index = 0;
  bool empty = false;
  if (is_disc(slot)) {
    index = discs_.add(std::move(name), hash, devices::optical::cd_from_image(image));
    empty = !discs_.current();
  } else if (is_cartridge(slot)) {
    auto& queue = cartridges_[slot - first_cartridge_];
    index = queue.add(std::move(name), hash, std::make_shared<devices::JrCartridge>(devices::load_jr_cartridge(image)));
    empty = !queue.current();
  } else if (is_floppy(slot)) {
    auto disk = std::make_shared<devices::PcDisk>(devices::load_pc_disk(image));
    index = floppies_[slot].add(std::move(name), hash, std::move(disk));
    empty = !floppies_[slot].current();
  } else {
    auto& queue = hard_disks_.at(hard_disk_index(slot));
    index = queue.add(std::move(name), hash, devices::DiskImage::open(std::move(image)));
    empty = !queue.current();
  }
  if (empty) {
    select(slot, index);
  }
  return index;
}

std::optional<std::size_t> Disks::add_file(std::size_t slot, const std::filesystem::path& path, std::string name,
                                           std::uint64_t identity) {
  if (!is_hard_disk(slot)) {
    return std::nullopt;
  }
  auto& queue = hard_disks_.at(hard_disk_index(slot));
  const std::size_t index = queue.add(std::move(name), identity, devices::DiskImage::open_file(path));
  if (!queue.current()) {
    select(slot, index);
  }
  return index;
}

std::optional<std::uint64_t> Disks::file_writes(std::size_t slot) const {
  if (!is_hard_disk(slot)) {
    return std::nullopt;
  }
  const devices::DiskImage* disk = hard_disk(hard_disk_index(slot));
  return disk != nullptr && disk->file_backed() ? std::optional(disk->changes()) : std::nullopt;
}

void Disks::file_parts(std::size_t slot,
                       const std::function<void(std::uint64_t, std::span<const std::uint8_t>)>& use) const {
  const devices::DiskImage* disk = is_hard_disk(slot) ? hard_disk(hard_disk_index(slot)) : nullptr;
  if (disk != nullptr) {
    disk->for_each_write([&](std::uint64_t sector, std::span<const std::uint8_t> bytes) {
      use(sector * devices::DiskImage::kSectorBytes, bytes);
    });
  }
}

void Disks::write_file_part(std::size_t slot, std::uint64_t offset, std::span<const std::uint8_t> bytes) {
  devices::DiskImage* disk = is_hard_disk(slot) ? hard_disk(hard_disk_index(slot)) : nullptr;
  constexpr std::size_t kSector = devices::DiskImage::kSectorBytes;
  for (std::size_t at = 0; disk != nullptr && at + kSector <= bytes.size(); at += kSector) {
    (void)disk->write((offset + at) / kSector, bytes.subspan(at).first<kSector>());
  }
}

void Disks::load(std::size_t drive) {
  arrival_[drive] = kNever;
  const auto* entry = floppies_[drive].current_entry();
  units_[drive].disk =
      entry != nullptr ? std::shared_ptr<devices::FluxDisk>(entry->value, &entry->value->disk) : nullptr;
  units_[drive].steps_per_track = track_steps(drive);
  changed_[drive] = true;
}

int Disks::track_steps(std::size_t drive) const {
  constexpr int kMostWideTracks = 43;
  const devices::FluxDisk* disk = units_[drive].disk.get();
  return types_[drive] == DriveType::k1200K && disk != nullptr && disk->cylinders() <= kMostWideTracks ? 2 : 1;
}

void Disks::select(std::size_t slot, std::optional<std::size_t> index) {
  if (is_cassette(slot)) {
    cassette_->select(index);
    return;
  }
  if (is_disc(slot)) {
    discs_.set_current(index);
    disc_changed_ = true;
    return;
  }
  if (is_cartridge(slot)) {
    cartridges_[slot - first_cartridge_].set_current(index);
    cartridge_changed_ = true;
    return;
  }
  if (!is_floppy(slot)) {
    hard_disks_.at(hard_disk_index(slot)).set_current(index);
    hard_disk_changed_ = true;
    return;
  }
  const bool swap = units_[slot].disk != nullptr && index.has_value();
  floppies_[slot].set_current(index);
  if (swap) {
    changed_[slot] = true;
    units_[slot].disk = nullptr; // out first, so the machine sees the change
    arrival_[slot] = time_ + kSwapTime;
  } else {
    load(slot);
  }
}

void Disks::remove(std::size_t slot, std::size_t index) {
  if (is_cassette(slot)) {
    cassette_->remove(index);
    return;
  }
  if (current(slot) == index) {
    select(slot, std::nullopt);
  }
  if (is_floppy(slot)) {
    floppies_[slot].remove(index);
  } else if (is_disc(slot)) {
    discs_.remove(index);
  } else if (is_cartridge(slot)) {
    cartridges_[slot - first_cartridge_].remove(index);
  } else {
    hard_disks_.at(hard_disk_index(slot)).remove(index);
  }
}

std::vector<std::string> Disks::queue(std::size_t slot) const {
  if (is_cassette(slot)) {
    return cassette_->names();
  }
  if (is_cartridge(slot)) {
    return cartridges_[slot - first_cartridge_].names();
  }
  if (is_disc(slot)) {
    return discs_.names();
  }
  return is_floppy(slot) ? floppies_[slot].names() : hard_disks_.at(hard_disk_index(slot)).names();
}

std::optional<std::size_t> Disks::current(std::size_t slot) const {
  if (is_cassette(slot)) {
    return cassette_->current();
  }
  if (is_cartridge(slot)) {
    return cartridges_[slot - first_cartridge_].current();
  }
  if (is_disc(slot)) {
    return discs_.current();
  }
  return is_floppy(slot) ? floppies_[slot].current() : hard_disks_.at(hard_disk_index(slot)).current();
}

std::optional<bool> Disks::write_protected(std::size_t slot) const {
  if (!is_floppy(slot) || floppies_[slot].current_entry() == nullptr) {
    return std::nullopt;
  }
  return floppies_[slot].current_entry()->value->disk.write_protected;
}

bool Disks::set_write_protected(std::size_t slot, bool on) {
  if (!is_floppy(slot) || floppies_[slot].current_entry() == nullptr) {
    return false;
  }
  floppies_[slot].current_entry()->value->disk.write_protected = on;
  return true;
}

std::optional<Disks::Written> Disks::written(std::size_t slot, std::size_t index) const {
  if (is_cassette(slot)) {
    return cassette_->written(index);
  }
  if (is_cartridge(slot) || is_disc(slot)) {
    return std::nullopt;
  }
  if (!is_floppy(slot)) {
    const auto& queue = hard_disks_.at(hard_disk_index(slot));
    if (index >= queue.size() || !queue.entries()[index].value->has_writes() ||
        queue.entries()[index].value->file_backed()) {
      return std::nullopt;
    }
    const std::string& name = queue.entries()[index].name;
    const bool compressed = name.size() > 4 && name.ends_with(".chd");
    return Written{queue.entries()[index].value->contents(), "img", compressed,
                   compressed ? "saved as a plain image: a CHD can't be written" : ""};
  }
  const auto& queue = floppies_[slot];
  if (index >= queue.size() || !queue.entries()[index].value->disk.has_writes()) {
    return std::nullopt;
  }
  const devices::PcDisk& disk = *queue.entries()[index].value;
  if (disk.geometry) {
    const std::string& name = queue.entries()[index].name;
    const auto dot = name.find_last_of('.');
    const auto& known = slots_[slot].extensions;
    std::string extension = dot == std::string::npos ? "img" : name.substr(dot + 1);
    std::ranges::transform(extension, extension.begin(),
                           [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    if (std::ranges::find(known, extension) == known.end()) {
      extension = "img";
    }
    return devices::checked_disk(
        disk.disk, devices::pc_sectors_from_flux(disk.disk, *disk.geometry), extension,
        [&](std::span<const std::uint8_t> image) { return devices::flux_from_pc_sectors(image, *disk.geometry); });
  }
  // The others' tracks aren't plain sectors: raw cells keep all of them.
  return Written{devices::hfe_from_flux(disk.disk), "hfe", true,
                 "saved as an HFE, which keeps the disk's tracks as they are"};
}

std::vector<emu::DriveActivity::Drive> Disks::drives() const {
  std::vector<DriveActivity::Drive> result;
  for (std::size_t i = 0; i < static_cast<std::size_t>(floppy_drives_); ++i) {
    const devices::FloppyDrive& unit = units_[i];
    const bool small = types_[i] == DriveType::k720K || types_[i] == DriveType::k1440K;
    result.push_back({small ? "3.5inch" : "5.25inch", unit.motor_on, unit.disk != nullptr, unit.steps_taken,
                      small || types_[i] == DriveType::k1200K ? 3 : 6});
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
    archive.sync("output", output_);
    archive.sync("interrupt", interrupt_);
    archive.sync("data_request", data_request_);
    archive.sync("rate", controller_.data_rate_kbps);
    archive.sync_array("changed", std::span(changed_));
    archive.sync_array("changed_at", std::span(changed_at_));
    for (std::size_t drive = 0; drive < kFloppyDrives; ++drive) {
      auto& queue = floppies_[drive];
      queue.sync_state(archive, drive == 0 ? "Drive A" : "Drive B");
      for (auto& entry : queue.entries()) {
        entry.value->disk.sync_writes(archive);
        archive.sync("protected", entry.value->disk.write_protected);
      }
      if (archive.is_reading()) {
        const auto* entry = queue.current_entry();
        const bool in = entry != nullptr && arrival_[drive] == kNever;
        units_[drive].disk = in ? std::shared_ptr<devices::FluxDisk>(entry->value, &entry->value->disk) : nullptr;
        units_[drive].steps_per_track = track_steps(drive);
      }
      units_[drive].sync_state(archive);
    }
    for (auto& queue : hard_disks_) {
      queue.sync_state(archive, "Hard disk");
      for (auto& entry : queue.entries()) {
        entry.value->sync_writes(archive);
      }
    }
    for (auto& queue : cartridges_) {
      queue.sync_state(archive, "Cartridge");
    }
    if (disc_slot_) {
      discs_.sync_state(archive, "CD-ROM");
    }
    if (archive.is_reading()) {
      write_output(output_);
    }
    controller_.sync_state(archive);
    if (cassette_) {
      cassette_->sync_state(archive);
    }
  });
  if (archive.is_reading()) {
    hard_disk_changed_ = true;
    cartridge_changed_ = false;
    disc_changed_ = true;
  }
}

} // namespace vitrine::cores::ibmpc

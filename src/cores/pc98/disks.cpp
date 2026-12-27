// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pc98/disks.h"

#include "common/hash.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/optical/cd_image/cd_bundle.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores::pc98 {
namespace {

constexpr int kControllerHz = 7'987'200;
constexpr std::int64_t kControllerTicks = kTicksPerSecond / kControllerHz;
// How finely the controller's time is cut: 2 us in a transfer, whose bytes are 16 us apart, 64 us otherwise.
constexpr std::int64_t kBusyStep = 16 * kControllerTicks;
constexpr std::int64_t kIdleStep = 512 * kControllerTicks;

// A hand swapping a disk.
constexpr std::int64_t kSwapTime = kTicksPerSecond / 2;

// Port BE.
constexpr int kHighDensity = 0x02;
constexpr int kMotorsAlways = 0x04;
// Ports 94 and CC.
constexpr int kReset = 0x80;
constexpr int kForceReady = 0x40;
constexpr int kMotor = 0x08;
constexpr int kDelayInterrupt = 0x04;
constexpr int kDelayStart = 0x01;
constexpr std::int64_t kDelay = 100 * kMillisecond;

// A little under 500 kbit/s: a 1.44 MB disk turning at 360 rpm, 600 kbit/s, must be out of the separator's reach.
constexpr int kHighRate = 490;
constexpr int kLowRate = 250;

std::string extension_of(const std::string& name) {
  const auto dot = name.find_last_of('.');
  std::string extension = dot == std::string::npos ? std::string{} : name.substr(dot + 1);
  std::ranges::transform(extension, extension.begin(),
                         [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
  return extension;
}

void check_hard_disk(const HardDiskImage& image, HardDiskBus bus) {
  if (bus == HardDiskBus::Sasi && image.sasi_type() < 0) {
    throw std::runtime_error(
        "This model's hard disks have 33 sectors of 256 bytes to a track, and 5 to 40 MB: the image is another size.");
  }
  if (bus == HardDiskBus::Ide && image.sector_bytes() != static_cast<int>(devices::IdeDisk::kSector)) {
    throw std::runtime_error("This model's hard disks have 512-byte sectors, and the image has others: it is for a "
                             "model with SASI disks.");
  }
}

} // namespace

Disks::Disks(const Options& options)
    : options_(options), units_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy2Hd),
                                devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy2Hd)},
      ide_(options.cd ? 2 : 1) {
  const std::vector<std::string> kTypes = devices::with_flux_extensions(
      {"d88", "88d", "98d", "d98", "fdi", "hdm", "xdf", "tfd", "dup", "2hd", "nfd", "dcp", "dcu", "flp", "img"});
  slots_.push_back({"drive_1", "Drive 1", kTypes});
  slots_.push_back({"drive_2", "Drive 2", kTypes});
  if (options.bus != HardDiskBus::None) {
    const std::vector<std::string> kHardDiskTypes{"hdi", "nhd", "hdd", "thd", "slh", "hda", "hds", "raw"};
    slots_.push_back({"hard_disk_1", "Hard disk 1", kHardDiskTypes});
    slots_.push_back({"hard_disk_2", "Hard disk 2", kHardDiskTypes});
  }
  if (options.cd) {
    slots_.push_back({"cd", "CD", {"chd", "cue", "iso"}});
    ide_.cable(1).connect_cd(0, true);
    ide_.cable(1).cd(0).set_name("NEC     ", "CD-ROM DRIVE:98 ");
  }
  controller_.host = this;
  controller_.clock_8mhz = true;
  controller_.ready_changes_share_irq = true;
  controller_.not_ready_seeks_take_time = true;
  // MS-DOS asks whether the disk has two sides, and reads it as a single-density 8-inch one if it has not.
  controller_.two_side_high = true;
  for (std::size_t i = 0; i < units_.size(); ++i) {
    controller_.drives[i] = &units_[i];
  }
  controller_.configure_timing(kControllerHz);
}

void Disks::reset(std::int64_t time) {
  time_ = time;
  next_event_ = time;
  interface_mode_ = 3;
  control_ = 0;
  high_capacity_.fill(false);
  delay_end_ = INT64_MAX;
  delay_done_ = false;
  interrupt_ = false;
  data_request_ = false;
  controller_.ready_tied = false;
  controller_.reset();
  set_speeds();
  set_motors();
  sasi_.reset();
  ide_.reset(time);
}

void Disks::set_speeds() {
  const bool high = (interface_mode_ & kHighDensity) != 0;
  for (std::size_t i = 0; i < units_.size(); ++i) {
    devices::FloppyDriveProfile profile = devices::FloppyDriveProfile::kFloppy2Hd;
    if (!high || high_capacity_[i]) {
      profile.rpm = 300;
    }
    units_[i].set_profile(profile);
  }
  controller_.data_rate_kbps = high || high_capacity_[0] || high_capacity_[1] ? kHighRate : kLowRate;
}

void Disks::set_motors() {
  // A 2HD disk always turns: Xanadu clears port 94h's motor bit and goes on reading.
  constexpr int kAlways = kMotorsAlways | kHighDensity;
  for (devices::FloppyDrive& unit : units_) {
    unit.motor_on = (interface_mode_ & kAlways) != 0 || (control_ & kMotor) != 0;
  }
}

bool Disks::any_ready() const {
  return std::ranges::any_of(units_, [](const devices::FloppyDrive& unit) { return unit.ready(); });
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
  if (time >= delay_end_) {
    delay_end_ = INT64_MAX;
    delay_done_ = (control_ & kDelayInterrupt) != 0;
  }
  next_event_ = time_ + (controller_.active() ? kBusyStep : kIdleStep);
  if (options_.bus == HardDiskBus::Sasi) {
    sasi_.run_to(time);
  } else if (options_.bus == HardDiskBus::Ide) {
    ide_.run_to(time);
  }
}

bool Disks::read(int port, std::uint8_t& value, std::int64_t time) {
  if (port == 0xBE) {
    value = static_cast<std::uint8_t>(0xF8 | (interface_mode_ & 3));
    return true;
  }
  if (port == 0x4BE) {
    value = static_cast<std::uint8_t>(0xFE | (options_.three_mode && high_capacity_[0] ? 1 : 0));
    return options_.three_mode;
  }
  if (((port & 0xF8) == 0x90) != high_density_ports()) {
    return false;
  }
  run_to(time);
  switch (port & 6) {
  case 0:
    value = controller_.read_status();
    break;
  case 2:
    value = controller_.read_data();
    break;
  case 4:
    delay_done_ = false;
    value = high_density_ports() ? 0x44 : static_cast<std::uint8_t>(0x64 | (any_ready() ? 0x10 : 0));
    break;
  default:
    return false;
  }
  return true;
}

bool Disks::write(int port, std::uint8_t value, std::int64_t time) {
  run_to(time);
  if (port == 0xBE) {
    interface_mode_ = value & 7;
    set_speeds();
    set_motors();
    return true;
  }
  if (port == 0x4BE) {
    const std::size_t drive = value >> 5 & 3;
    if (options_.three_mode && (value & 0x10) != 0 && drive < kFloppyDrives) {
      high_capacity_[drive] = (value & 1) != 0;
      set_speeds();
    }
    return options_.three_mode;
  }
  if (((port & 0xF8) == 0x90) != high_density_ports()) {
    return false;
  }
  switch (port & 6) {
  case 2:
    controller_.write_data(value);
    break;
  case 4:
    write_control(value, high_density_ports(), time);
    break;
  default:
    return false;
  }
  run_to(time);
  return true;
}

void Disks::write_control(std::uint8_t value, bool high_density, std::int64_t time) {
  const int rising = value & ~control_;
  control_ = value;
  if ((rising & kReset) != 0) {
    controller_.reset();
    interrupt_ = false;
    data_request_ = false;
  }
  controller_.ready_tied = (value & kForceReady) != 0;
  delay_done_ = false;
  if (!high_density && (rising & kDelayStart) != 0) {
    // The 2DD interface times the motor's start for the program, and interrupts when it is up to speed.
    delay_end_ = time + kDelay;
  }
  set_motors();
}

bool Disks::light_on() const {
  if (options_.bus == HardDiskBus::Sasi ? sasi_.active() : options_.bus == HardDiskBus::Ide && ide_.active()) {
    return true;
  }
  return std::ranges::any_of(units_, [](const devices::FloppyDrive& unit) { return unit.ready(); }) &&
         controller_.active();
}

// ---- media ----

std::size_t Disks::add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) {
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  if (const std::size_t disk = hard_disk_of(slot); disk != kNone) {
    auto hard_disk = std::make_shared<HardDiskImage>(std::move(image), extension_of(name));
    check_hard_disk(*hard_disk, options_.bus);
    const auto index = hard_disks_[disk].add(std::move(name), hash, std::move(hard_disk));
    if (!hard_disks_[disk].current()) {
      select(slot, index);
    }
    return index;
  }
  if (slot >= kFloppyDrives) {
    const auto index = discs_.add(std::move(name), hash, devices::optical::cd_from_image(image));
    if (!discs_.current()) {
      select(slot, index);
    }
    return index;
  }
  auto floppy = std::make_shared<Floppy>();
  floppy->extension = extension_of(name);
  floppy->image = devices::read_pc98_disk(image, floppy->extension);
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
  units_[drive].disk = entry != nullptr ? flux(entry->value) : nullptr;
}

void Disks::connect_hard_disk(std::size_t number) {
  const auto* entry = hard_disks_[number].current_entry();
  HardDiskImage* image = entry != nullptr ? entry->value.get() : nullptr;
  if (options_.bus == HardDiskBus::Sasi) {
    sasi_.connect(static_cast<int>(number), image);
  } else {
    ide_.cable(0).connect_disk(static_cast<int>(number), image);
  }
}

void Disks::connect_disc() {
  const auto* entry = discs_.current_entry();
  ide_.cable(1).set_disc(0, entry != nullptr ? entry->value.get() : nullptr);
}

void Disks::select(std::size_t slot, std::optional<std::size_t> index) {
  if (const std::size_t disk = hard_disk_of(slot); disk != kNone) {
    hard_disks_[disk].set_current(index);
    connect_hard_disk(disk);
  } else if (slot >= kFloppyDrives) {
    discs_.set_current(index);
    connect_disc();
  } else {
    select_floppy(slot, index);
  }
}

void Disks::select_floppy(std::size_t slot, std::optional<std::size_t> index) {
  auto& queue = floppies_.at(slot);
  const bool swap = units_[slot].disk != nullptr && index.has_value();
  queue.set_current(index);
  if (swap) {
    // Out first, so the machine sees the change.
    units_[slot].disk = nullptr;
    arrival_[slot] = time_ + kSwapTime;
  } else {
    load(slot);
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
  if (slot >= kFloppyDrives || floppies_[slot].current_entry() == nullptr) {
    return std::nullopt;
  }
  return floppies_[slot].current_entry()->value->image.disk.write_protected;
}

bool Disks::set_write_protected(std::size_t slot, bool on) {
  if (slot >= kFloppyDrives || floppies_[slot].current_entry() == nullptr) {
    return false;
  }
  floppies_[slot].current_entry()->value->image.disk.write_protected = on;
  return true;
}

std::optional<std::size_t> Disks::add_file(std::size_t slot, const std::filesystem::path& path, std::string name,
                                           std::uint64_t identity) {
  const std::size_t disk = hard_disk_of(slot);
  if (disk == kNone) {
    return std::nullopt;
  }
  auto hard_disk = std::make_shared<HardDiskImage>(path, extension_of(name));
  check_hard_disk(*hard_disk, options_.bus);
  const auto index = hard_disks_[disk].add(std::move(name), identity, std::move(hard_disk));
  if (!hard_disks_[disk].current()) {
    select(slot, index);
  }
  return index;
}

const HardDiskImage* Disks::streamed(std::size_t slot) const {
  const std::size_t disk = hard_disk_of(slot);
  const auto* entry = disk != kNone ? hard_disks_[disk].current_entry() : nullptr;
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
    hard_disks_[hard_disk_of(slot)].current_entry()->value->store().write(offset, bytes);
  }
}

std::optional<std::vector<std::uint8_t>> Disks::merge_files(std::size_t slot,
                                                            std::span<const emu::NamedFile> files) const {
  if (slot < kFloppyDrives) {
    return devices::merge_flux_streams(files);
  }
  return options_.cd && slot + 1 == slots_.size() ? devices::optical::cd_bundle_from_files(files) : std::nullopt;
}

std::optional<Disks::Written> Disks::written(std::size_t slot, std::size_t index) const {
  if (const std::size_t disk = hard_disk_of(slot); disk != kNone) {
    const auto& queue = hard_disks_[disk];
    if (index >= queue.size() || queue.entries()[index].value->store().from_file() ||
        !queue.entries()[index].value->store().has_writes()) {
      return std::nullopt;
    }
    return Written{queue.entries()[index].value->store().contents(), extension_of(queue.entries()[index].name)};
  }
  return slot < kFloppyDrives ? written_floppy(slot, index) : std::nullopt;
}

std::optional<Disks::Written> Disks::written_floppy(std::size_t slot, std::size_t index) const {
  const auto& queue = floppies_.at(slot);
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
  const bool converted = floppy.extension != "d88" && floppy.extension != "88d" && floppy.extension != "98d";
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
  for (const devices::FloppyDrive& unit : units_) {
    result.push_back({options_.three_half_inch ? "3.5inch" : "5.25inch", unit.motor_on && unit.disk != nullptr,
                      unit.disk != nullptr, unit.steps_taken, 3});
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
    archive.sync_array("high_capacity", std::span(high_capacity_));
    archive.sync("interface_mode", interface_mode_);
    archive.sync("control", control_);
    archive.sync("delay_end", delay_end_);
    archive.sync("delay_done", delay_done_);
    archive.sync("interrupt", interrupt_);
    archive.sync("data_request", data_request_);
    if (archive.is_reading()) {
      set_speeds();
    }
    for (std::size_t drive = 0; drive < kFloppyDrives; ++drive) {
      auto& queue = floppies_[drive];
      queue.sync_state(archive, slots_[drive].label);
      for (auto& entry : queue.entries()) {
        entry.value->image.disk.sync_writes(archive);
        archive.sync("protected", entry.value->image.disk.write_protected);
      }
      if (archive.is_reading()) {
        const auto* entry = queue.current_entry();
        const bool in = entry != nullptr && arrival_[drive] == INT64_MAX;
        units_[drive].disk = in ? flux(entry->value) : nullptr;
      }
      units_[drive].sync_state(archive);
    }
    if (options_.bus != HardDiskBus::None) {
      for (std::size_t disk = 0; disk < kHardDisks; ++disk) {
        hard_disks_[disk].sync_state(archive, slots_[kFloppyDrives + disk].label);
        for (auto& entry : hard_disks_[disk].entries()) {
          entry.value->store().sync_writes(archive);
        }
        if (archive.is_reading()) {
          connect_hard_disk(disk);
        }
      }
    }
    if (options_.cd) {
      discs_.sync_state(archive, "CD");
      if (archive.is_reading()) {
        connect_disc();
      }
    }
    if (options_.bus == HardDiskBus::Sasi) {
      sasi_.sync_state(archive);
    } else if (options_.bus == HardDiskBus::Ide) {
      ide_.sync_state(archive);
    }
    archive.sync("ready_tied", controller_.ready_tied);
    controller_.sync_state(archive);
  });
}

} // namespace vitrine::cores::pc98

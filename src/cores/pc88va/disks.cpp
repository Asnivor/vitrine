// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Angelo Salese
// Derived from: MAME @ db241df3f0 src/mame/nec/pc88va.cpp (the floppy interface's ports)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/pc88va/disks.h"

#include "common/hash.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"

#include <algorithm>
#include <array>

namespace vitrine::cores::pc88va {
namespace {

constexpr int kControllerHz = 7'987'200;
constexpr std::int64_t kControllerTicks = kTicksPerSecond / kControllerHz;
// How finely the controller's time is cut: 2 us in a transfer, whose bytes are 16 us apart, 64 us otherwise.
constexpr std::int64_t kBusyStep = 16 * kControllerTicks;
constexpr std::int64_t kIdleStep = 512 * kControllerTicks;

// The disk unit's Z80 runs at 4 MHz, near enough half the processor's clock.
constexpr std::int64_t kUnitTicks = 2 * kProcessorTicks;
constexpr std::int64_t kUnitAwake = kTicksPerSecond;

// A hand swapping a disk.
constexpr std::int64_t kSwapTime = kTicksPerSecond / 2;

// Port 1B2.
constexpr int kFastClock = 0x20; // 8 MHz, for 2HD; otherwise 4.8
// Port 1B6.
constexpr int kReset = 0x80;
constexpr int kForceReady = 0x40;
constexpr int kReadyControl = 0x20;
constexpr int kTimerInterrupt = 0x04;
constexpr int kTimerStart = 0x01;
constexpr std::int64_t kTimer = 100 * kMillisecond;

constexpr int kHighRate = 500;
constexpr int kLowRate = 250;

std::string extension_of(const std::string& name) {
  const auto dot = name.find_last_of('.');
  std::string extension = dot == std::string::npos ? std::string{} : name.substr(dot + 1);
  std::ranges::transform(extension, extension.begin(),
                         [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
  return extension;
}

// The main ROM uses two commands of the disk unit's that a PC-8801 has not (E000:60CD and 708F in the VA2's):
// - 25h, at power-on, as it takes the drives over. It waits without a limit for two bytes: the drives' density bits, as
//   in port 1B2, and whether their motors are turning.
// - 26h, as it gives them back, with the same two bytes as parameters.
// The machine's own disk unit ROM, vasubsys.rom, has both (1607h and 1615h).
bool knows_handover(std::span<const std::uint8_t> rom) {
  constexpr std::size_t kCommandLoop = 0x176B;
  constexpr std::array<std::uint8_t, 6> kCheck{0xFE, 0x25, 0x28, 0x12, 0xFE, 0x26}; // CP 25h / JR Z / CP 26h
  return rom.size() == 0x2000 && std::equal(kCheck.begin(), kCheck.end(), rom.begin() + kCommandLoop);
}

// The PC-8801MA's ROM, which can stand in for it, knows only commands below 25h, so it gets the two here, in the free
// space at its end. 25h is answered with two zeros: the main ROM then starts the motors and sets the density itself.
// What comes with 26h is dropped, and the unit's drives are as it left them itself.
std::vector<std::uint8_t> with_handover_commands(std::span<const std::uint8_t> rom) {
  constexpr std::size_t kCheck = 0x00ED; // CP 25h / RET NC, after a command has been received
  constexpr std::size_t kAdded = 0x1FC0;
  constexpr std::array<std::uint8_t, 3> kMaCheck{0xFE, 0x25, 0xD0};
  constexpr std::array<std::uint8_t, 3> kJump{0xC3, 0xC0, 0x1F}; // JP 1FC0h
  constexpr std::array<std::uint8_t, 20> kCommands{
      0xFE, 0x25,       // CP 25h
      0x28, 0x08,       // JR Z,answer
      0xFE, 0x26,       // CP 26h
      0x28, 0x09,       // JR Z,take
      0xD0,             // RET NC
      0xC3, 0xF0, 0x00, // JP 00F0h: the commands it has
      0xAF, 0xDF,       // answer: XOR A / RST 18h, which sends A
      0xAF, 0xDF,       // XOR A / RST 18h
      0xC9,             // RET
      0xD7, 0xD7,       // take: RST 10h / RST 10h, which receive
      0xC9,             // RET
  };
  std::vector<std::uint8_t> result(rom.begin(), rom.end());
  if (!knows_handover(rom) && result.size() == 0x2000 &&
      std::equal(kMaCheck.begin(), kMaCheck.end(), result.begin() + kCheck)) {
    std::ranges::copy(kJump, result.begin() + kCheck);
    std::ranges::copy(kCommands, result.begin() + kAdded);
  }
  return result;
}

} // namespace

Disks::Disks(std::span<const std::uint8_t> unit_rom)
    : units_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy2Hd),
             devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy2Hd)} {
  const std::vector<std::string> kTypes = devices::with_flux_extensions(
      {"d88", "88d", "98d", "d98", "fdi", "hdm", "xdf", "tfd", "dup", "2hd", "nfd", "dcp", "dcu", "flp", "img"});
  slots_.push_back({"drive_1", "Drive 1", kTypes});
  slots_.push_back({"drive_2", "Drive 2", kTypes});
  controller_.host = this;
  controller_.clock_8mhz = true;
  controller_.ready_changes_share_irq = true;
  controller_.not_ready_seeks_take_time = true;
  controller_.two_side_high = true;
  for (std::size_t i = 0; i < kDrives; ++i) {
    controller_.drives[i] = &units_[i];
  }
  controller_.configure_timing(kControllerHz);
  if (!unit_rom.empty()) {
    unit_.install(with_handover_commands(unit_rom));
    unit_fitted_ = true;
    unit_knows_handover_ = knows_handover(unit_rom);
  }
}

void Disks::reset(std::int64_t time) {
  time_ = time;
  unit_time_ = time;
  unit_awake_ = time + kUnitAwake;
  next_event_ = time;
  direct_ = false;
  mode_ = 0;
  control_ = 0;
  timer_end_ = INT64_MAX;
  timer_interrupt_ = false;
  new_interrupt_ = false;
  interrupt_ = false;
  data_request_ = false;
  controller_.ready_tied = false;
  controller_.reset();
  if (unit_fitted_) {
    unit_.reset();
  }
  for (devices::FloppyDrive& unit : units_) {
    unit.motor_on = false;
  }
  set_speeds();
}

void Disks::set_speeds() {
  for (std::size_t i = 0; i < kDrives; ++i) {
    devices::FloppyDriveProfile profile = devices::FloppyDriveProfile::kFloppy2Hd;
    // RV0 and RV1: 1 for 2HD, which turns at 360 rpm.
    profile.rpm = (mode_ & (1 << i)) != 0 ? 360 : 300;
    units_[i].set_profile(profile);
  }
  controller_.data_rate_kbps = (mode_ & kFastClock) != 0 ? kHighRate : kLowRate;
}

// There is one pair of drives, which the processor's controller and the unit's take turns with: each goes on with them
// as the other left them.
void Disks::hand_over(bool to_processor) {
  if (!unit_knows_handover_) {
    return;
  }
  if (to_processor) {
    mode_ = unit_.drive_mode();
    set_speeds();
  } else {
    unit_.drive_mode(static_cast<std::uint8_t>(mode_));
  }
  for (std::size_t i = 0; i < kDrives; ++i) {
    (to_processor ? units_[i] : unit_.drives_[i]).continue_from(to_processor ? unit_.drives_[i] : units_[i]);
  }
}

void Disks::run_to(std::int64_t time) {
  const std::int64_t clocks = (time - time_) / kControllerTicks;
  if (clocks > 0) {
    controller_.clock(static_cast<int>(clocks));
    time_ += clocks * kControllerTicks;
  }
  const bool unit_runs = unit_fitted_ && (!direct_ || time < unit_awake_);
  if (unit_runs) {
    while (unit_time_ + kUnitTicks <= time) {
      unit_.clock();
      unit_time_ += kUnitTicks;
    }
  } else {
    unit_time_ = time;
  }
  for (std::size_t drive = 0; drive < kDrives; ++drive) {
    if (time >= arrival_[drive]) {
      load(drive);
    }
  }
  if (time >= timer_end_) {
    timer_end_ += kTimer;
    if ((control_ & kTimerInterrupt) != 0) {
      timer_interrupt_ = true;
      new_interrupt_ = true;
    }
  }
  next_event_ = std::min(time + (controller_.active() ? kBusyStep : kIdleStep), timer_end_);
}

std::uint8_t Disks::read(int port, std::int64_t time) {
  run_to(time);
  switch (port) {
  case 0x1B6: // RDY
    return units_[0].ready() || units_[1].ready() ? 0x10 : 0x00;
  case 0x1B8:
    return controller_.read_status();
  case 0x1BA:
    return controller_.read_data();
  default:
    return 0;
  }
}

void Disks::write(int port, std::uint8_t value, std::int64_t time) {
  run_to(time);
  switch (port) {
  case 0x1B0:
    if (direct_ != ((value & 1) != 0)) {
      direct_ = !direct_;
      hand_over(direct_);
    }
    break;
  case 0x1B2:
    mode_ = value;
    set_speeds();
    break;
  case 0x1B4: // M0 and M1
    for (std::size_t i = 0; i < kDrives; ++i) {
      units_[i].motor_on = (value & (1 << i)) != 0;
    }
    break;
  case 0x1B6:
    write_control(value, time);
    break;
  case 0x1BA:
    controller_.write_data(value);
    break;
  default:
    break;
  }
  run_to(time);
}

void Disks::write_control(std::uint8_t value, std::int64_t time) {
  const int rising = value & ~control_;
  control_ = value;
  timer_interrupt_ = false;
  if ((rising & kReset) != 0) {
    controller_.reset();
    interrupt_ = false;
    data_request_ = false;
  }
  if ((value & kReadyControl) != 0) {
    controller_.ready_tied = (value & kForceReady) != 0;
  }
  if ((value & kTimerStart) == 0) {
    timer_end_ = INT64_MAX;
  } else if ((rising & kTimerStart) != 0) {
    timer_end_ = time + kTimer;
  }
}

bool Disks::take_new_interrupt() {
  const bool taken = new_interrupt_;
  new_interrupt_ = false;
  return taken && direct_;
}

std::uint8_t Disks::read_unit(int port, std::int64_t time) {
  unit_awake_ = time + kUnitAwake;
  run_to(time);
  return unit_fitted_ ? unit_.read(port) : 0xFF;
}

void Disks::write_unit(int port, std::uint8_t value, std::int64_t time) {
  unit_awake_ = time + kUnitAwake;
  run_to(time);
  if (unit_fitted_) {
    unit_.write(port, value);
  }
}

// ---- media ----

std::size_t Disks::add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) {
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  auto floppy = std::make_shared<Floppy>();
  floppy->extension = extension_of(name);
  floppy->image = devices::read_pc98_disk(image, floppy->extension);
  auto& queue = queues_.at(slot);
  const auto index = queue.add(std::move(name), hash, std::move(floppy));
  if (!queue.current()) {
    select(slot, index);
  }
  return index;
}

void Disks::put_in(std::size_t drive, const std::shared_ptr<Floppy>& floppy) {
  const std::shared_ptr<devices::FluxDisk> disk =
      floppy != nullptr ? std::shared_ptr<devices::FluxDisk>(floppy, &floppy->image.disk) : nullptr;
  units_[drive].disk = disk;
  unit_.drives_[drive].disk = disk;
}

void Disks::load(std::size_t drive) {
  arrival_[drive] = INT64_MAX;
  const auto* entry = queues_[drive].current_entry();
  put_in(drive, entry != nullptr ? entry->value : nullptr);
}

void Disks::select(std::size_t slot, std::optional<std::size_t> index) {
  auto& queue = queues_.at(slot);
  const bool swap = units_[slot].disk != nullptr && index.has_value();
  queue.set_current(index);
  if (swap) {
    // Out first, so the machine sees the change.
    put_in(slot, nullptr);
    arrival_[slot] = time_ + kSwapTime;
  } else {
    load(slot);
  }
}

void Disks::remove(std::size_t slot, std::size_t index) {
  if (current(slot) == index) {
    select(slot, std::nullopt);
  }
  queues_.at(slot).remove(index);
}

std::optional<bool> Disks::write_protected(std::size_t slot) const {
  const auto* entry = queues_.at(slot).current_entry();
  return entry != nullptr ? std::optional(entry->value->image.disk.write_protected) : std::nullopt;
}

bool Disks::set_write_protected(std::size_t slot, bool on) {
  const auto* entry = queues_.at(slot).current_entry();
  if (entry == nullptr) {
    return false;
  }
  entry->value->image.disk.write_protected = on;
  return true;
}

std::optional<std::vector<std::uint8_t>> Disks::merge_files(std::size_t /*slot*/,
                                                            std::span<const emu::NamedFile> files) const {
  return devices::merge_flux_streams(files);
}

std::optional<Disks::Written> Disks::written(std::size_t slot, std::size_t index) const {
  const auto& queue = queues_.at(slot);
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
  for (std::size_t i = 0; i < kDrives; ++i) {
    const devices::FloppyDrive& other = unit_.drives_[i];
    const bool turning = units_[i].motor_on || other.motor_on;
    result.push_back({"5.25inch", turning && units_[i].disk != nullptr, units_[i].disk != nullptr,
                      units_[i].steps_taken + other.steps_taken, 3});
  }
  return result;
}

emu::DiskInfo::Live Disks::disk_live(int drive) const {
  const auto index = static_cast<std::size_t>(drive);
  const devices::FloppyDrive& unit = direct_ ? units_.at(index) : unit_.drives_.at(index);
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
    const auto* entry = queues_[index].current_entry();
    last = {disk, disk->changes(),
            devices::disk_info_report(devices::analyse_disk(*disk), entry != nullptr ? entry->name : std::string{})};
  }
  return last.report;
}

void Disks::sync_state(emu::StateArchive& archive) {
  archive.section("disks", 1, [&] {
    archive.sync("time", time_);
    archive.sync("unit_time", unit_time_);
    archive.sync("unit_awake", unit_awake_);
    archive.sync("next_event", next_event_);
    archive.sync_array("arrival", std::span(arrival_));
    archive.sync("direct", direct_);
    archive.sync("mode", mode_);
    archive.sync("control", control_);
    archive.sync("timer_end", timer_end_);
    archive.sync("timer_interrupt", timer_interrupt_);
    archive.sync("new_interrupt", new_interrupt_);
    archive.sync("interrupt", interrupt_);
    archive.sync("data_request", data_request_);
    if (archive.is_reading()) {
      set_speeds();
    }
    for (std::size_t drive = 0; drive < kDrives; ++drive) {
      auto& queue = queues_[drive];
      queue.sync_state(archive, slots_[drive].label);
      for (auto& entry : queue.entries()) {
        entry.value->image.disk.sync_writes(archive);
        archive.sync("protected", entry.value->image.disk.write_protected);
      }
      if (archive.is_reading()) {
        const auto* entry = queue.current_entry();
        put_in(drive, entry != nullptr && arrival_[drive] == INT64_MAX ? entry->value : nullptr);
      }
      units_[drive].sync_state(archive);
    }
    archive.sync("ready_tied", controller_.ready_tied);
    controller_.sync_state(archive);
    if (unit_fitted_) {
      unit_.sync_state(archive);
    }
  });
}

} // namespace vitrine::cores::pc88va

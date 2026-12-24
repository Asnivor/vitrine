// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/applix/disk_card.h"

#include "devices/storage/floppy/formats/disk_formats.h"

#include <algorithm>
#include <string_view>
#include <utility>

namespace vitrine::cores::applix {
namespace {

constexpr std::uint16_t kRamStart = 0x6000;
constexpr std::uint16_t kBankStart = 0x8000;
constexpr std::size_t kBankSize = 0x8000;
constexpr std::size_t kFixedRam = kBankStart - kRamStart;

// The ports' high address lines pick a device, A5 to A7 and, for the first four, A3 and A4.
constexpr std::uint8_t kStatusPort = 0x00;
constexpr std::uint8_t kDrivePort = 0x08;
constexpr std::uint8_t kDataPort = 0x18;
constexpr std::uint8_t kControllerPort = 0x40;
constexpr std::uint8_t kSmallDevices = 0xF8;
constexpr std::uint8_t kLargeDevices = 0xE0;
constexpr std::uint8_t kStatusDataPort = 0x04; // A2 of the data port: the byte is a status

constexpr std::uint8_t kNotReady = 0x01;   // read: the selected drive has no turning disk
constexpr std::uint8_t kNotChanged = 0x02; // read: always high here, and the card's program doesn't look at it
constexpr std::uint8_t kFromDrive = kNotReady | kNotChanged;
constexpr std::uint8_t kFirstDrive = 0x04;
constexpr std::uint8_t kSecondDrive = 0x08;
constexpr std::uint8_t kMotor = 0x10;
constexpr std::uint8_t kSide = 0x20;
constexpr std::uint8_t kBank = 0x40;

// 80 cylinders of two sides, five sectors of 1K numbered from 1.
constexpr std::size_t kDiskSize = 819'200;
constexpr devices::DiskGeometry kGeometry{80, 2, 5, 1024, 1, 84};

FluxStationSetup disk_setup() {
  FluxStationSetup setup;
  setup.clock_hz = DiskCard::kClockHz;
  setup.extensions = {"raw", "dsk"};
  setup.load = [](std::span<const std::uint8_t> image, std::string_view /*name*/) {
    return image.size() == kDiskSize ? devices::flux_from_raw_sectors(image, kGeometry)
                                     : devices::load_disk_image(image);
  };
  setup.written_as = "dsk";
  setup.profile = [](const devices::FluxDisk* /*disk*/) { return devices::FloppyDriveProfile::kFloppy35; };
  return setup;
}

} // namespace

DiskCard::DiskCard(std::vector<std::uint8_t> rom)
    : rom_(std::move(rom)), ram_(kFixedRam + 2 * kBankSize), cpu_(Link{this}), drives_(disk_setup()) {}

void DiskCard::power_on() {
  std::ranges::fill(ram_, std::uint8_t{0});
  reset();
}

void DiskCard::reset() {
  cpu_.Reset();
  drives_.controller().reset();
  select_drive(0);
  given_ = false;
  is_command_ = false;
  taken_ = true;
  is_status_ = false;
}

void DiskCard::catch_up(std::int64_t cycles) {
  while (clock_ < cycles) {
    cpu_.ExecuteOne();
    ++clock_;
  }
}

std::uint8_t DiskCard::take_data() {
  taken_ = true;
  return to_computer_;
}

void DiskCard::give(std::uint8_t value, bool command) {
  to_card_ = value;
  given_ = true;
  is_command_ = command;
}

std::size_t DiskCard::ram_offset(std::uint16_t address) const {
  if (address < kBankStart) {
    return address - kRamStart;
  }
  return kFixedRam + ((drive_control_ & kBank) != 0 ? kBankSize : 0) + (address - kBankStart);
}

std::uint8_t DiskCard::read(std::uint16_t address) const {
  return address < kRamStart ? rom_[address] : ram_[ram_offset(address)];
}

void DiskCard::write(std::uint16_t address, std::uint8_t value) {
  if (address >= kRamStart) {
    ram_[ram_offset(address)] = value;
  }
}

std::uint8_t DiskCard::read_port(std::uint16_t port) {
  const auto low = static_cast<std::uint8_t>(port & 0xFF);
  if ((low & kLargeDevices) == kControllerPort) {
    drives_.catch_up(clock_);
    return drives_.controller().read(low & 3);
  }
  switch (low & kSmallDevices) {
  case kStatusPort: {
    constexpr std::uint8_t kIsCommand = 0x01;
    constexpr std::uint8_t kGiven = 0x02;
    constexpr std::uint8_t kTaken = 0x04;
    constexpr std::uint8_t kNoTest = 0x08; // the test switch
    return static_cast<std::uint8_t>((is_command_ ? kIsCommand : 0) | (given_ ? kGiven : 0) | (taken_ ? kTaken : 0) |
                                     kNoTest);
  }
  case kDrivePort:
    return static_cast<std::uint8_t>((drive_control_ & ~kFromDrive) | drive_lines());
  case kDataPort:
    given_ = false;
    return to_card_;
  default:
    return 0;
  }
}

void DiskCard::write_port(std::uint16_t port, std::uint8_t value) {
  const auto low = static_cast<std::uint8_t>(port & 0xFF);
  if ((low & kLargeDevices) == kControllerPort) {
    drives_.catch_up(clock_);
    drives_.controller().write(low & 3, value);
    return;
  }
  switch (low & kSmallDevices) {
  case kDrivePort:
    select_drive(value);
    break;
  case kDataPort:
    to_computer_ = value;
    taken_ = false;
    is_status_ = (low & kStatusDataPort) != 0;
    break;
  default:
    break;
  }
}

int DiskCard::selected_drive() const {
  if ((drive_control_ & kSecondDrive) != 0) {
    return 1;
  }
  return (drive_control_ & kFirstDrive) != 0 ? 0 : -1;
}

// The card waits for the ready line before it writes, whenever it finds the disk standing still.
std::uint8_t DiskCard::drive_lines() {
  const int drive = selected_drive();
  const bool ready = drive >= 0 && drives_.drive(drive).disk != nullptr && drives_.drive(drive).motor_on;
  return static_cast<std::uint8_t>(kNotChanged | (ready ? 0 : kNotReady));
}

void DiskCard::select_drive(std::uint8_t value) {
  drives_.catch_up(clock_);
  drive_control_ = value;
  drives_.controller().select(selected_drive(), (value & kSide) != 0 ? 1 : 0);
  for (int index = 0; index < FluxStation::kDrives; ++index) {
    drives_.drive(index).motor_on = (value & kMotor) != 0;
  }
}

void DiskCard::sync_state(emu::StateArchive& archive) {
  archive.section("disk_card", 1, [&] {
    archive.sync("clock", clock_);
    archive.sync_array("ram", std::span(ram_));
    archive.sync("drive_control", drive_control_);
    archive.sync("to_card", to_card_);
    archive.sync("to_computer", to_computer_);
    archive.sync("given", given_);
    archive.sync("is_command", is_command_);
    archive.sync("taken", taken_);
    archive.sync("is_status", is_status_);
    cpu_.sync_state(archive);
    drives_.sync_state(archive);
  });
}

} // namespace vitrine::cores::applix

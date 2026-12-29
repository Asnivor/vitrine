// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Michael Zapf
// Derived from: MAME @ db241df3f0
//               src/devices/bus/hexbus/hx5102.cpp (the memory map, the serial bus's bits, the wait circuit and the
//   one-shots)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/storage/drives/hx5102/hx5102.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace vitrine::devices {
namespace {

// The latches' bits, from 17E0 of the serial bus on.
constexpr int kFirstBit = 0x17E0 / 2;
constexpr int kLatchBits = 16;
enum Output { kMotor = 1, kInwards = 3, kStep = 5, kWatch = 6, kRunning = 7, kFirstSelect = 8, kWait = 14 };

// The 74123's: 200K with 47 uF, and with 10 uF.
constexpr int kMotorCycles = static_cast<int>(std::int64_t{Hx5102::kClockHz} * 423 / 100);
constexpr int kWatchCycles = Hx5102::kClockHz / 10 * 9;

constexpr std::uint16_t kRamBase = 0xE000;

FloppyDriveProfile mechanism() {
  FloppyDriveProfile profile;
  profile.cylinders = 40;
  profile.sides = 2;
  profile.spin_up_ms = 500;
  return profile;
}

} // namespace

namespace hx5102_detail {
std::uint8_t Link::read(std::uint16_t address) { return drive_->read(address); }
void Link::write(std::uint16_t address, std::uint8_t value) { drive_->write(address, value); }
bool Link::cru_read(int bit) { return drive_->cru_read(bit); }
void Link::cru_write(int bit, bool level) { drive_->cru_write(bit, level); }
} // namespace hx5102_detail

Hx5102::Hx5102(std::vector<std::uint8_t> rom, Hexbus& bus, std::size_t device)
    : rom_(std::move(rom)), bus_chip_(bus, device), drives_{FloppyDrive(mechanism()), FloppyDrive(mechanism())} {
  if (rom_.size() != kRomBytes) {
    throw std::runtime_error("The HX5102 disk drive needs its 16K of ROM.");
  }
  controller_.configure_timing(kClockHz);
  controller_.ready_tied = true;
  for (FloppyDrive& drive : drives_) {
    drive.configure_timing(kClockHz);
  }
  power_on();
}

void Hx5102::power_on() {
  ram_.fill(0);
  std::ranges::fill(cpu_.memory(), std::uint8_t{0});
  outputs_ = 0;
  motor_left_ = watch_left_ = 0;
  holding_ = false;
  bus_chip_.reset();
  controller_.reset();
  select_drive();
  cpu_.reset();
}

// The wait circuit works while it is switched on and both one-shots run.
bool Hx5102::waits() const {
  return holding_ && output(kWait) && motor_left_ > 0 && watch_left_ > 0 && !controller_.int_pending() &&
         !controller_.data_request();
}

int Hx5102::step() {
  holding_ = waits();
  const int cycles = holding_ ? 1 : cpu_.step();
  run_devices(cycles);
  return cycles;
}

void Hx5102::run_devices(int cycles) {
  motor_left_ = std::max(motor_left_ - cycles, 0);
  watch_left_ = std::max(watch_left_ - cycles, 0);
  for (FloppyDrive& drive : drives_) {
    drive.motor_on = motor_left_ > 0;
  }
  // The controller turns the drive that it has.
  controller_.clock(cycles);
}

void Hx5102::select_drive() {
  FloppyDrive* selected = &no_drive_; // one, not both
  if (output(kFirstSelect) != output(kFirstSelect + 1)) {
    selected = &drives_[output(kFirstSelect) ? 0 : 1];
  }
  controller_.drives.fill(selected);
}

std::uint8_t Hx5102::peek(std::uint16_t address) const {
  if (Tms9995State::on_chip(address)) {
    return cpu_.peek_on_chip(address);
  }
  if (address < 0xC000) {
    return rom_[address % kRomBytes];
  }
  return address >= kRamBase && address < kRamBase + ram_.size() ? ram_[address - kRamBase] : std::uint8_t{0};
}

std::uint8_t Hx5102::read(std::uint16_t address) {
  switch (address) {
  case 0xF7E0:
    return controller_.read_status();
  case 0xF7E2:
  case 0xF7EA:
    return controller_.dma_read();
  case 0xF7E4:
    return controller_.read_data();
  case 0xF7F0:
  case 0xF7F2:
    return bus_chip_.read(address >> 1 & 1);
  default:
    return peek(address);
  }
}

void Hx5102::write(std::uint16_t address, std::uint8_t value) {
  if (address >= kRamBase && address < kRamBase + ram_.size()) {
    ram_[address - kRamBase] = value;
    return;
  }
  switch (address) {
  case 0xF7E8:
    controller_.write_data(value);
    break;
  case 0xF7E2:
  case 0xF7EA:
    controller_.dma_write(value);
    break;
  case 0xF7EC:
    holding_ = true;
    break;
  case 0xF7F8:
  case 0xF7FA:
    bus_chip_.write(address >> 1 & 1, value);
    break;
  default:
    break;
  }
}

bool Hx5102::cru_read(int bit) const {
  constexpr int kFirstSwitch = 4; // closed for 40 tracks, one for each drive
  constexpr int kSwitches = 4;
  switch (bit - kFirstBit) {
  case 0:
    return controller_.int_pending();
  case 1:
    return motor_left_ > 0;
  case 2:
    return watch_left_ > 0;
  default:
    return bit >= kFirstBit + kFirstSwitch && bit < kFirstBit + kFirstSwitch + kSwitches;
  }
}

void Hx5102::cru_write(int bit, bool level) {
  const int number = bit - kFirstBit;
  if (number < 0 || number >= kLatchBits) {
    return;
  }
  const bool rises = level && !output(number);
  const auto mask = static_cast<std::uint16_t>(1U << number);
  outputs_ = static_cast<std::uint16_t>(level ? outputs_ | mask : outputs_ & ~mask);
  switch (number) {
  case kMotor:
    motor_left_ = rises ? kMotorCycles : motor_left_;
    break;
  case kWatch:
    watch_left_ = rises ? kWatchCycles : watch_left_;
    break;
  case kStep:
    if (rises) {
      controller_.drives[0]->step(output(kInwards));
    }
    break;
  case kRunning:
    if (!level) {
      controller_.reset();
    }
    break;
  case kFirstSelect:
  case kFirstSelect + 1:
    select_drive();
    break;
  default:
    break;
  }
}

void Hx5102::sync_state(emu::StateArchive& archive) {
  archive.section("hx5102", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync("outputs", outputs_);
    archive.sync("motor_left", motor_left_);
    archive.sync("watch_left", watch_left_);
    archive.sync("holding", holding_);
    cpu_.sync_state(archive);
    bus_chip_.sync_state(archive);
    controller_.sync_state(archive);
    for (std::size_t number = 0; number < kDrives; ++number) {
      archive.section("drive" + std::to_string(number), 1, [&] { drives_[number].sync_state(archive); });
    }
  });
  if (archive.is_reading()) {
    select_drive();
  }
}

} // namespace vitrine::devices

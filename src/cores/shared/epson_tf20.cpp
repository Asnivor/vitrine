// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/epson_tf20.h"

#include <algorithm>
#include <stdexcept>
#include <string_view>

namespace vitrine::cores {
namespace {

constexpr devices::DiskGeometry kGeometry = {40, 2, 16, 256, 1, 54};
constexpr int kProcessorHz = 4'000'000;
constexpr int kClocksPerBit = 16;
constexpr int kDataBits = 8;

enum Port : std::uint8_t { kSerial = 0xF0, kRomOff = 0xF6, kSwitches = 0xF7, kMotors = 0xF8, kStatus = 0xFA, kData };

} // namespace

EpsonTf20::EpsonTf20(std::span<const std::uint8_t> rom, std::uint8_t address, std::size_t first_slot)
    : DiskDrives(kGeometry, {"img", "ima", "dsk", "d88", "imd", "td0"},
                 {devices::FloppyDriveProfile::kFloppy525, "5.25inch", false, 0, 2, static_cast<int>(first_slot)}),
      address_(address) {
  if (rom.size() != kRomSize) {
    throw std::runtime_error("The TF-20 needs its ROM of 2K");
  }
  std::ranges::copy(rom, rom_.begin());
  fdc_.drives = {&drives_[0], &drives_[1], nullptr, nullptr};
  fdc_.uses_format_gap = true; // sixteen sectors of 256 bytes need it
  fdc_.configure_timing(kProcessorHz);
  serial_.set_upd7201(true);
  serial_.set_receive_fifo(true);
  serial_.set_transmit_listener(
      [](void* unit, int channel, std::uint8_t byte) {
        if (channel == 0) {
          auto& self = *static_cast<EpsonTf20*>(unit);
          self.shift_ = 1u << (kDataBits + 1) | static_cast<std::uint32_t>(byte) << 1; // stop, data and start
          self.sending_ = (kDataBits + 2) * kClocksPerBit;
        }
      },
      this);
  power_on();
}

void EpsonTf20::power_on() {
  ram_.fill(0);
  rom_off_ = false;
  in_clock_ = 0;
  sending_ = 0;
  cpu_.ResetLine();
  fdc_.reset();
  serial_.reset();
  serial_.set_dcd(0, false);
  serial_.set_dcd(1, false);
  serial_.set_cts(1, false);
  set_motors(false);
}

void EpsonTf20::receive(bool level) {
  if (in_clock_ == 0) {
    in_clock_ = level ? 0 : 1;
    return;
  }
  ++in_clock_;
  if (in_clock_ % kClocksPerBit != kClocksPerBit / 2) { // the middle of a bit
    return;
  }
  const std::uint32_t bit = in_clock_ / kClocksPerBit;
  if (bit == 0) {
    in_clock_ = level ? 0 : in_clock_; // too short for a start bit
  } else if (bit <= kDataBits) {
    in_ = static_cast<std::uint8_t>(in_ >> 1 | (level ? 0x80 : 0));
  } else {
    in_clock_ = 0;
    if (level) {
      serial_.receive(0, in_);
    }
  }
}

void EpsonTf20::run_clock(bool receive_line, bool select_line) {
  receive(receive_line);
  serial_.set_cts(0, select_line);
  if (sending_ > 0 && --sending_ % kClocksPerBit == 0) {
    shift_ >>= 1;
  }
  serial_.clock(0);
  serial_.clock(1);
  // 4 MHz for the line's 614,400 Hz
  constexpr std::uint32_t kStep = 625, kOne = 96;
  for (part_ += kStep; part_ >= kOne; part_ -= kOne) {
    ++time_;
    cpu_.FlagI = fdc_.int_line();
    cpu_.ExecuteOne();
  }
  run(fdc_, time_);
}

std::uint8_t EpsonTf20::Link::ReadMemory(std::uint16_t address) {
  constexpr std::uint16_t kUpperHalf = 0x8000;
  return address < kUpperHalf && !unit_->rom_off_ ? unit_->rom_[address % kRomSize] : unit_->ram_[address];
}

void EpsonTf20::Link::WriteMemory(std::uint16_t address, std::uint8_t value) { unit_->ram_[address] = value; }

std::uint8_t EpsonTf20::Link::ReadHardware(std::uint16_t port) {
  EpsonTf20& unit = *unit_;
  switch (port & 0xFF) {
  case kSerial:
  case kSerial + 1:
  case kSerial + 2:
  case kSerial + 3:
    return unit.serial_.read(port >> 1 & 1, (port & 1) != 0);
  case kRomOff:
    unit.rom_off_ = true;
    return 0xFF;
  case kSwitches:
    return unit.address_;
  case kMotors:
    unit.run(unit.fdc_, unit.time_);
    unit.fdc_.terminal_count();
    return 0xFF;
  case kStatus:
    unit.run(unit.fdc_, unit.time_);
    return unit.fdc_.read_status();
  case kData:
    unit.run(unit.fdc_, unit.time_);
    return unit.fdc_.read_data();
  default:
    return 0xFF;
  }
}

void EpsonTf20::Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  EpsonTf20& unit = *unit_;
  switch (port & 0xFF) {
  case kSerial:
  case kSerial + 1:
  case kSerial + 2:
  case kSerial + 3:
    unit.serial_.write(port >> 1 & 1, (port & 1) != 0, value);
    break;
  case kMotors:
    unit.set_motors((value & 1) != 0);
    break;
  case kData:
    unit.run(unit.fdc_, unit.time_);
    unit.fdc_.write_data(value);
    break;
  default:
    break;
  }
}

void EpsonTf20::sync_state(emu::StateArchive& archive, std::string_view name) {
  archive.section(name, 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync("rom_off", rom_off_);
    archive.sync("time", time_);
    archive.sync("part", part_);
    archive.sync("in", in_);
    archive.sync("in_clock", in_clock_);
    archive.sync("shift", shift_);
    archive.sync("sending", sending_);
    cpu_.sync_state(archive);
    serial_.sync_state(archive);
    sync_station(archive, fdc_);
  });
}

} // namespace vitrine::cores

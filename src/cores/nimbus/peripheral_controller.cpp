// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Phill Harvey-Smith, Carl
// Derived from: MAME @ db241df3f0 src/mame/rm/rmnimbus_m.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/nimbus/peripheral_controller.h"

#include <array>
#include <cstddef>
#include <utility>

namespace vitrine::cores::nimbus {
namespace {

constexpr std::int64_t kCrystalHz = 11'059'200;
constexpr int kClocksPerCycle = 12;

// The flags as the 8031 reads them.
constexpr int kInIsCommand = 0x01;
constexpr int kInAvailable = 0x02;
constexpr int kInReadPending = 0x04; // the 80186 hasn't taken the byte for it yet
// And as the 80186 does.
constexpr int kOutIsStatus = 0x01;
constexpr int kOutReadPending = 0x02;
constexpr int kOutAvailable = 0x04;

// Port 1, the EEPROM's lines.
constexpr int kEepromClock = 0x01;
constexpr int kEepromDataIn = 0x02;
constexpr int kEepromDataOut = 0x04;
constexpr int kEepromSelect = 0x08;

void change(std::uint8_t& flags, int set, int clear) { flags = static_cast<std::uint8_t>((flags & ~clear) | set); }

} // namespace

PeripheralController::PeripheralController(std::span<const std::uint8_t> rom, std::int64_t clock_hz)
    : rom_(rom.begin(), rom.end()), clock_hz_(clock_hz), processor_(Link{this}, rom_) {}

void PeripheralController::reset() {
  to_controller_ = 0;
  to_controller_status_ = 0;
  to_host_ = 0;
  to_host_status_ = 0;
  interrupts_ = 0;
  eeprom_listens_ = false;
  processor_.reset();
}

void PeripheralController::run_to(std::int64_t clock) {
  const std::int64_t cycle = clock_hz_ * kClocksPerCycle;
  credit_ += (clock - clock_) * kCrystalHz;
  clock_ = clock;
  while (credit_ >= cycle) {
    credit_ -= processor_.step() * cycle;
  }
}

// ---- the 80186's side ----

std::uint8_t PeripheralController::read(bool status) {
  if (status) {
    return to_host_status_;
  }
  change(to_controller_status_, 0, kInReadPending);
  change(to_host_status_, 0, kOutAvailable);
  return to_host_;
}

void PeripheralController::write(bool command, std::uint8_t value) {
  to_controller_ = value;
  change(to_controller_status_, kInAvailable | (command ? kInIsCommand : 0), kInIsCommand);
  change(to_host_status_, kOutReadPending, 0);
}

std::uint8_t PeripheralController::take_interrupts() { return std::exchange(interrupts_, std::uint8_t{0}); }

// ---- its own ----

std::uint8_t PeripheralController::external_read(std::uint16_t address) {
  if ((address & 2) != 0) {
    interrupts_ |= kByteTaken;
  }
  if ((address & 1) != 0) {
    return to_controller_status_;
  }
  change(to_host_status_, 0, kOutReadPending);
  change(to_controller_status_, 0, kInAvailable);
  return to_controller_;
}

void PeripheralController::external_write(std::uint16_t address, std::uint8_t value) {
  to_host_ = value;
  change(to_controller_status_, kInReadPending, 0);
  switch (address & 3) {
  case 0:
    change(to_host_status_, kOutAvailable, kOutIsStatus);
    break;
  case 1:
    change(to_host_status_, kOutAvailable | kOutIsStatus, 0);
    break;
  case 2:
    change(to_host_status_, kOutAvailable, kOutIsStatus);
    interrupts_ |= kByteReady;
    break;
  default:
    change(to_host_status_, kOutIsStatus, 0);
    interrupts_ |= kStatusReady;
    break;
  }
}

std::uint8_t PeripheralController::port_in(int port) const {
  if (port == 1) {
    return static_cast<std::uint8_t>((eeprom_port_ & ~kEepromDataOut) | (eeprom_.output() ? kEepromDataOut : 0));
  }
  return 0xFF;
}

void PeripheralController::port_out(int port, std::uint8_t value) {
  if (port != 1) {
    return;
  }
  const bool selected = (value & kEepromSelect) != 0;
  const bool data = (value & kEepromDataIn) != 0;
  const bool clock_fell = (value & kEepromClock) == 0 && (eeprom_port_ & kEepromClock) != 0;
  // The ROM selects the chip with the data line high and gives it a clock before the start bit, which the chip doesn't
  // take for one.
  if (!selected || (eeprom_port_ & kEepromSelect) == 0) {
    eeprom_listens_ = selected && !data;
  } else if (!data || clock_fell) {
    eeprom_listens_ = true;
  }
  eeprom_.set_lines(selected, (value & kEepromClock) != 0, data && eeprom_listens_);
  eeprom_port_ = value;
}

// ---- the settings ----

std::vector<std::uint8_t> PeripheralController::settings() const {
  std::vector<std::uint8_t> bytes;
  for (std::size_t i = 0; i < kWords; ++i) {
    bytes.push_back(static_cast<std::uint8_t>(eeprom_.words()[i]));
    bytes.push_back(static_cast<std::uint8_t>(eeprom_.words()[i] >> 8));
  }
  return bytes;
}

void PeripheralController::load_settings(std::span<const std::uint8_t> bytes) {
  if (bytes.size() != kWords * 2) {
    return;
  }
  // The chip has a quarter of the words of the one it is modelled with, whose upper address bits it doesn't have.
  std::array<std::uint16_t, devices::Nmc93c46::kWords> words{};
  for (std::size_t i = 0; i < words.size(); ++i) {
    const std::size_t at = i % kWords * 2;
    words[i] = static_cast<std::uint16_t>(bytes[at] | bytes[at + 1] << 8);
  }
  eeprom_.set_words(words);
}

void PeripheralController::sync_state(emu::StateArchive& archive) {
  archive.section("peripheral_controller", 1, [&] {
    processor_.sync_state(archive);
    eeprom_.sync_state(archive);
    archive.sync("to_controller", to_controller_);
    archive.sync("to_controller_status", to_controller_status_);
    archive.sync("to_host", to_host_);
    archive.sync("to_host_status", to_host_status_);
    archive.sync("interrupts", interrupts_);
    archive.sync("eeprom_port", eeprom_port_);
    archive.sync("eeprom_listens", eeprom_listens_);
    archive.sync("clock", clock_);
    archive.sync("credit", credit_);
  });
}

} // namespace vitrine::cores::nimbus

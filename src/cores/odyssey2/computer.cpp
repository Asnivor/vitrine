// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) hap (BSD-3-Clause)
// Derived from: MAME @ db241df3f0 src/devices/bus/odyssey2/chess.cpp, homecomp.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors. The tape's carrier.

#include "cores/odyssey2/computer.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::odyssey2 {
namespace {

constexpr std::size_t kChessRam = 0x800;
constexpr std::size_t kHomeRam = 0x4000;

// The Home Computer Module's ports go by a line each.
constexpr std::uint8_t kNotLatches = 0x80;
constexpr std::uint8_t kNotTape = 0x40;

} // namespace

Computer::Computer(Kind kind, std::vector<std::uint8_t> rom, Tape tape)
    : kind_(kind), rom_(std::move(rom)), ram_(kind == Kind::Chess ? kChessRam : kHomeRam), tape_(std::move(tape)),
      link_{this}, cpu_(link_) {
  rom_.resize(rom_size(kind), 0xFF);
  power_on();
}

void Computer::power_on() {
  std::ranges::fill(ram_, std::uint8_t{0});
  control_ = 0xFF;
  to_console_ = 0;
  from_console_ = 0;
  waits_ = false;
  cpu_.Reset();
  cpu_.FlagI = false;
}

// P11 holds the chess module's processor. The Home Computer Module's has its interrupt on P10, and stops with both low.
bool Computer::held() const { return (control_ & (kind_ == Kind::Chess ? 0x02 : 0x03)) == 0; }

void Computer::port1(std::uint8_t value) {
  const bool was_held = held();
  control_ = value;
  if (held() && !was_held) {
    cpu_.ResetLine();
  }
  cpu_.FlagI = kind_ == Kind::HomeComputer && !held() && (value & 0x01) == 0;
}

void Computer::run(int clocks) {
  for (int clock = 0; clock < clocks && !held(); ++clock) {
    cpu_.ExecuteOne();
  }
}

// ---- the console's side ----

bool Computer::selected_for_reading() const { return (control_ & (kind_ == Kind::Chess ? 0x11 : 0x02)) == 0; }
bool Computer::selected_for_writing() const { return (control_ & (kind_ == Kind::Chess ? 0x11 : 0x10)) == 0; }

std::optional<std::uint8_t> Computer::read(std::uint8_t address) {
  constexpr std::uint8_t kLatch = 0xA0;
  if ((address & kLatch) != kLatch || !selected_for_reading()) {
    return std::nullopt;
  }
  waits_ = false;
  return to_console_;
}

void Computer::write(std::uint8_t address, std::uint8_t value) {
  if ((address & 0x80) != 0 && selected_for_writing()) {
    from_console_ = value;
  }
}

// ---- the processor's ----

std::optional<std::size_t> Computer::ram_at(std::uint16_t address) const {
  constexpr std::uint16_t kChess = 0xE000;
  constexpr std::uint16_t kHome = 0x8000;
  if (kind_ == Kind::Chess) {
    return address >= kChess ? std::optional<std::size_t>(address % kChessRam) : std::nullopt;
  }
  return address >= kHome && address < kHome + kHomeRam ? std::optional<std::size_t>(address - kHome) : std::nullopt;
}

std::uint8_t Computer::Link::ReadMemory(std::uint16_t address) {
  if (address < computer_->rom_.size()) {
    return computer_->rom_[address];
  }
  const auto at = computer_->ram_at(address);
  return at ? computer_->ram_[*at] : std::uint8_t{0xFF};
}

void Computer::Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (const auto at = computer_->ram_at(address)) {
    computer_->ram_[*at] = value;
  }
}

std::uint8_t Computer::Link::ReadHardware(std::uint16_t port) {
  if (computer_->kind_ == Kind::Chess) {
    return computer_->from_console_;
  }
  constexpr std::uint8_t kTaken = 0x01;
  constexpr std::uint8_t kCarrier = 0x80;
  std::uint8_t value = 0;
  if ((port & kNotLatches) == 0) {
    value |= computer_->from_console_;
  }
  if ((port & kNotTape) == 0) {
    value |= computer_->waits_ ? std::uint8_t{0} : kTaken;
    value |= computer_->tape_.carrier() ? kCarrier : std::uint8_t{0};
  }
  return value;
}

void Computer::Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  if (computer_->kind_ == Kind::Chess || (port & kNotLatches) == 0) {
    computer_->to_console_ = value;
    computer_->waits_ = true;
  }
  if (computer_->kind_ == Kind::HomeComputer && (port & kNotTape) == 0) {
    constexpr std::uint8_t kMotor = 0x81;
    constexpr std::uint8_t kLevel = 0x02;
    computer_->tape_.control((value & kMotor) != 0, (value & kLevel) != 0);
  }
}

void Computer::sync_state(emu::StateArchive& archive) {
  archive.section("odyssey2.computer", 1, [&] {
    cpu_.sync_state(archive);
    archive.sync_vector("ram", ram_);
    archive.sync("control", control_);
    archive.sync("to_console", to_console_);
    archive.sync("from_console", from_console_);
    archive.sync("waits", waits_);
  });
}

} // namespace vitrine::cores::odyssey2

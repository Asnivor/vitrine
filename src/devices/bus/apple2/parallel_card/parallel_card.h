// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Vas Crabb
// Derived from: MAME @ db241df3f0 src/devices/bus/a2bus/a2pic.cpp, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later (the printer)

#pragma once

#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace vitrine::devices {

// The bytes that a printer makes of what the Apple II sends: seven bits of each, since the machine's text has bit 7 set,
// but all eight in an Epson's graphics.
class AppleTextPrinter {
public:
  std::uint8_t receive(std::uint8_t value) {
    const auto text = static_cast<std::uint8_t>(value & 0x7f);
    switch (state_) {
    case State::Text:
      if (text == kEscape) {
        state_ = State::Command;
      }
      return text;
    case State::Command:
      state_ = text == '*'                                                  ? State::Density
               : text == 'K' || text == 'L' || text == 'Y' || text == 'Z' ? State::Low
                                                                          : State::Text;
      return text;
    case State::Density:
      state_ = State::Low;
      return value;
    case State::Low:
      left_ = value;
      state_ = State::High;
      return value;
    case State::High:
      left_ = static_cast<std::uint16_t>(left_ | (value & 0x1f) << 8);
      state_ = left_ != 0 ? State::Graphics : State::Text;
      return value;
    case State::Graphics:
      if (--left_ == 0) {
        state_ = State::Text;
      }
      return value;
    }
    return value;
  }
  void sync_state(emu::StateArchive& ar) {
    ar.sync("PrinterState", state_);
    ar.sync("PrinterLeft", left_);
  }

private:
  static constexpr std::uint8_t kEscape = 0x1b;
  enum class State : std::uint8_t { Text, Command, Density, Low, High, Graphics };
  State state_ = State::Text;
  std::uint16_t left_ = 0; // of the graphics
};

// Apple's Parallel Printer Interface Card with a printer on it. See README.md. Its times are in the bus's cycles.
class ParallelCard {
public:
  static constexpr std::size_t kRomSize = 0x200;

  explicit ParallelCard(std::vector<std::uint8_t> rom) : rom_(std::move(rom)) { rom_.resize(kRomSize, 0xff); }

  void reset() {
    strobes_itself_ = false;
    busy_until_ = 0;
  }

  // The slot's page.
  [[nodiscard]] std::uint8_t peek_rom(std::uint8_t offset, std::uint64_t now) const {
    constexpr std::uint8_t kMoved = 0x40;
    const bool waits = (offset & 0x80) != 0 && now < busy_until_;
    const int at = (offset & 0x40) == 0 || waits ? offset | kMoved : offset & ~kMoved;
    return rom_[kPrinterProgram + static_cast<std::size_t>(at)];
  }
  [[nodiscard]] std::uint8_t read_rom(std::uint8_t offset, std::uint64_t now) {
    strobes_itself_ = true;
    return peek_rom(offset, now);
  }
  void write_rom() { strobes_itself_ = true; }

  // The ports. `bus`: what an empty bus shows.
  [[nodiscard]] std::uint8_t peek_port(unsigned port, std::uint8_t bus, std::uint64_t now) const {
    constexpr std::uint8_t kReady = 0xdf; // selected, with paper, no fault
    switch (port & 7) {
    case 3: return kReady;
    case 4: return static_cast<std::uint8_t>((bus & 0x7e) | (now < busy_until_ ? 0 : 0x80) | 1);
    default: return bus;
    }
  }
  void read_port(unsigned port) {
    if ((port & 7) == 7) {
      strobes_itself_ = false;
    }
  }
  // The byte for the paper, when the write strobes one.
  [[nodiscard]] std::optional<std::uint8_t> write_port(unsigned port, std::uint8_t value, std::uint64_t now) {
    switch (port & 7) {
    case 0:
      data_ = value;
      if (!strobes_itself_) {
        return std::nullopt;
      }
      break;
    case 2: break;
    case 7: strobes_itself_ = false; return std::nullopt;
    default: return std::nullopt;
    }
    busy_until_ = now + kPrintCycles;
    return printer_.receive(data_);
  }

  void sync_state(emu::StateArchive& ar) {
    ar.section("ParallelCard", 1, [&] {
      ar.sync("Data", data_);
      ar.sync("StrobesItself", strobes_itself_);
      ar.sync("BusyUntil", busy_until_);
      printer_.sync_state(ar);
    });
  }

private:
  static constexpr std::size_t kPrinterProgram = 0x100; // the other half is for a Centronics printer
  static constexpr std::uint64_t kPrintCycles = 102;

  std::vector<std::uint8_t> rom_;
  AppleTextPrinter printer_;
  std::uint8_t data_ = 0xff;
  bool strobes_itself_ = false;
  std::uint64_t busy_until_ = 0;
};

} // namespace vitrine::devices

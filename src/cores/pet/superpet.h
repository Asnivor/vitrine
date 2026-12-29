// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/bus/pet/superpet.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/io/mos6551/mos6551.h"
#include "devices/io/mos6702/mos6702.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::pet {

// The two boards that make an 8032 a SuperPET, but for the 6809 itself, which the core has: 64K of RAM seen 4K at a
// time at &9000, the 6809's ROMs, a 6551 and the 6702, with the Super-OS/9 board (docs/pet.md, "The SuperPET").
class SuperPet {
public:
  enum class Switch : std::uint8_t { Low, High, Program }; // its two switches: 6809/6502, and read only/read and write

  SuperPet(Switch processor, Switch ram) : processor_(processor), ram_switch_(ram) {}

  void reset() {
    system_ = 0;
    bank_ = 0;
    serial_.reset();
    key_.reset();
  }

  [[nodiscard]] bool runs_6809() const { return !level(processor_, 0); }
  [[nodiscard]] bool writable() const { return level(ram_switch_, 1); }
  [[nodiscard]] bool diagnostic() const { return (system_ & 8) != 0; } // pulls the user port's DIAG line down

  // The Super-OS/9 board, between the 6809 and its socket: with bit 6 of the bank latch the 6809 sees the 64K of RAM
  // and nothing else, not even the latch. SYNC is the way back: while the 6809 waits in it the board clears the latch
  // and pulls FIRQ, unless bit 5 forbids it.
  [[nodiscard]] bool all_ram() const { return (bank_ & 0x40) != 0; }
  [[nodiscard]] bool waiting_in_sync() {
    if ((bank_ & 0x20) != 0) {
      return false;
    }
    bank_ = 0;
    return true;
  }

  [[nodiscard]] bool is_window(std::uint16_t address) const { return all_ram() || (address >> 12) == 9; }
  [[nodiscard]] bool is_port(std::uint16_t address) const { return !all_ram() && (address >> 8) == 0xEF; }
  // Where the 6809 finds ROMs of its own.
  [[nodiscard]] bool is_rom(std::uint16_t address) const {
    return !all_ram() && ((address >= 0xA000 && address < 0xE800) || address >= 0xF000);
  }
  [[nodiscard]] std::uint8_t rom_at(std::uint16_t address) const { return rom[address - 0xA000u]; }

  [[nodiscard]] std::size_t window(std::uint16_t address) const {
    return all_ram() ? address : (static_cast<std::size_t>(bank_ & 15) << 12) | (address & 0xFFFu);
  }

  [[nodiscard]] std::uint8_t peek_port(std::uint16_t address) const {
    switch (address & 0xFC) {
    case 0xE0:
      return key_.read();
    case 0xF0:
      return serial_.peek(address);
    default:
      return 0xFF;
    }
  }
  [[nodiscard]] std::uint8_t read_port(std::uint16_t address) {
    return (address & 0xFC) == 0xF0 ? serial_.read(address) : peek_port(address);
  }
  void write_port(std::uint16_t address, std::uint8_t value) {
    switch (address & 0xFC) {
    case 0xE0:
      key_.write(value);
      break;
    case 0xF0:
      serial_.write(address, value);
      serial_.sent.clear(); // (nothing is on the line)
      break;
    case 0xF8:
      if ((bank_ & 0x80) != 0) {
        system_ = value;
      }
      break;
    case 0xFC:
      bank_ = value;
      break;
    default:
      break;
    }
  }

  void sync_state(emu::StateArchive& ar) {
    ar.section("superpet", 1, [&] {
      ar.sync_array("RAM", std::span(ram));
      ar.sync("System", system_);
      ar.sync("Bank", bank_);
      serial_.sync_state(ar);
      key_.sync_state(ar);
    });
  }

  std::array<std::uint8_t, 0x10000> ram{};
  std::array<std::uint8_t, 0x6000> rom{}; // &A000 on

private:
  [[nodiscard]] bool level(Switch at, int bit) const {
    return at == Switch::Program ? ((system_ >> bit) & 1) != 0 : at == Switch::High;
  }

  Switch processor_, ram_switch_;
  std::uint8_t system_ = 0, bank_ = 0;
  devices::Mos6551 serial_{0x00};
  devices::Mos6702 key_;
};

} // namespace vitrine::cores::pet

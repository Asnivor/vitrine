// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Andrei I. Holub
// Derived from: MAME @ db241df3f0
//               src/mame/sinclair/next/specnext_divmmc.cpp and .h, and specnext.cpp (the entry points)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::specnext {

// The Next's divMMC: a ROM of 8K and RAM of 16 pages that come into the lowest 16K by port &E3, or by themselves when
// the CPU fetches an opcode from one of the addresses that registers &B8 to &BB choose.
class DivMmc {
public:
  // Registers &B8 to &BB: the RST addresses that count, those that do so whichever ROM is in, those whose own opcode
  // comes from divMMC already, and the other addresses.
  struct EntryPoints {
    std::uint8_t restarts;
    std::uint8_t any_rom;
    std::uint8_t at_once;
    std::uint8_t others;
  };

  void reset() {
    port_ = 0;
    held_ = false;
    hold_ = false;
    at_once_ = false;
    button_ = false;
  }

  void write(std::uint8_t value) { port_ = static_cast<std::uint8_t>((port_ & kKeepsRom) | (value & 0xCF)); }
  [[nodiscard]] std::uint8_t read() const { return port_; }
  // Register &09 bit 3: the RAM's page 3 is no longer in the ROM's place.
  void release_ram() { port_ = static_cast<std::uint8_t>(port_ & ~kKeepsRom); }

  void press_button() { button_ = true; }
  // RETN, or the automatic entry turned off.
  void leave() {
    held_ = false;
    hold_ = false;
    button_ = false;
  }

  // Around the fetch of an opcode below &4000: whether what is mapped changes for it, and after it. `rom3` says that
  // the 48K's ROM is there to be read.
  bool begin_fetch(std::uint16_t address, const EntryPoints& entries, bool rom3) {
    const bool was_in = held_;
    bool in_now = false;
    bool in_after = false;
    bool out_after = false;
    if ((address & 0xFFC7) == 0) {
      const int restart = address >> 3;
      const bool counts = ((entries.restarts >> restart) & 1) != 0 && (((entries.any_rom >> restart) & 1) != 0 || rom3);
      in_now = counts && ((entries.at_once >> restart) & 1) != 0;
      in_after = counts;
    } else if (address == 0x0066) {
      in_now = button_ && (entries.others & 0x02) != 0;
      in_after = in_now || (button_ && (entries.others & 0x01) != 0);
    } else if (address >= 0x1FF8 && address < 0x2000) {
      out_after = (entries.others & 0x40) != 0;
    } else if (address >= 0x3D00 && address < 0x3E00) { // TR-DOS's
      in_now = rom3 && (entries.others & 0x80) != 0;
      in_after = in_now;
    } else if (rom3) { // the ROM's tape routines
      in_after = (address == 0x04C6 && (entries.others & 0x04) != 0) ||
                 (address == 0x0562 && (entries.others & 0x08) != 0) ||
                 (address == 0x04D7 && (entries.others & 0x10) != 0) ||
                 (address == 0x056A && (entries.others & 0x20) != 0);
    }
    at_once_ = in_now;
    hold_ = in_after || (held_ && !out_after);
    return in_now && !was_in;
  }
  bool end_fetch() {
    const bool before = held_ || at_once_;
    at_once_ = false;
    held_ = hold_;
    if (held_) {
      button_ = false;
    }
    return before != held_;
  }

  // What is in the lowest 16K.
  [[nodiscard]] bool in() const { return (port_ & kIn) != 0 || held_ || at_once_; }
  [[nodiscard]] bool ram_for_rom() const { return (port_ & kKeepsRom) != 0; }
  [[nodiscard]] int page() const { return port_ & 0x0F; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("divmmc", 1, [&] {
      archive.sync("port", port_);
      archive.sync("held", held_);
      archive.sync("button", button_);
    });
    if (archive.is_reading()) {
      hold_ = held_;
      at_once_ = false;
    }
  }

private:
  static constexpr int kIn = 0x80;
  static constexpr int kKeepsRom = 0x40; // the RAM's page 3 in the ROM's place, until a reset or register &09

  std::uint8_t port_ = 0; // &E3
  bool held_ = false;     // it came in by itself
  bool hold_ = false;     // and will be in, or not, after this fetch
  bool at_once_ = false;  // in for this fetch already
  bool button_ = false;   // its NMI button was pressed, and it hasn't come in since
};

} // namespace vitrine::cores::specnext

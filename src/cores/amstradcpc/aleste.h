// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/i8253/i8253.h"
#include "devices/rtc/mc146818/mc146818.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::cores::cpc {

// What Patisonic's Aleste 520EX (Omsk, 1993) adds to a CPC 6128: the extend port at &FABF, the mapper over its 512K,
// a palette of 64 colours, a timer that recolours a band of the screen, and a clock with battery-backed memory.
//
// Written from the makers' own documents ("Programming" and the circuit's description, with the listings of the PROMs)
// and the redrawn circuit board (LasDesu's Aleste-520EX repository, read for the facts in it), which name the parts
// below (D32, D62, ...). MAME's Amstrad driver (Kevin Thacker, Barry Rodewald) was the first guide to the port.
class AlesteBoard {
public:
  static constexpr int kPages = 32;  // of 16K
  static constexpr int kVideoPages = 4;
  static constexpr std::size_t kColourRomSize = 2048;

  explicit AlesteBoard(std::vector<std::uint8_t> colour_rom);

  // RESET reaches the extend port only: the mapper is a RAM, and the clock has its battery.
  // The port at 0 also takes the clock's strobes away.
  void reset() {
    extend_ = 0;
    strobes_ = 0;
  }
  void sync_state(emu::StateArchive& ar);

  // ---- the extend port (D32) ----
  // A10 and A8 low, A7 high, A6 low (D74, D44): &FABF.
  [[nodiscard]] static bool decodes_extend(std::uint16_t port) { return (port & 0x05C0) == 0x0080; }
  void write_extend(std::uint8_t value) { extend_ = value; }
  [[nodiscard]] bool addresses_swapped() const { return (extend_ & 0x01) != 0; }  // HIGHTY
  [[nodiscard]] bool high_resolution() const { return (extend_ & 0x02) != 0; }    // HIGHTX
  [[nodiscard]] bool mapper_on() const { return (extend_ & 0x04) != 0; }          // MAPMOD
  [[nodiscard]] bool picture_on() const { return (extend_ & 0x08) != 0; }         // BLAKS: low clears the colour latch
  [[nodiscard]] bool timer_selected() const { return (extend_ & 0x10) != 0; }     // CS53
  [[nodiscard]] bool clock_selected() const { return (extend_ & 0x20) != 0; }     // CSAY

  // ---- the mapper (D87, D88) ----
  // A Gate Array write with bits 7 and 6 set. With the mapper off the four registers are one, the 6128's RAM
  // configuration, which the MAPPER PROM (D28) turns into pages.
  void write_page(std::uint16_t port, std::uint8_t value);
  [[nodiscard]] std::uint8_t read_page(std::uint16_t port) const;
  [[nodiscard]] int page(int section) const;
  // The processor sees the video pages in the high resolution's order: A11 and A14 of the RAM changed over (D24).
  [[nodiscard]] bool section_swapped(int section) const {
    return addresses_swapped() && registers_[register_of(section)] < kVideoPages;
  }
  [[nodiscard]] static std::size_t swap_address(std::size_t address) {
    return (address & ~std::size_t{0x4800}) | ((address >> 3) & 0x0800) | ((address << 3) & 0x4000);
  }

  // ---- the colours (D62) ----
  // The colour PROM's byte for an ink's write: 2 bits a gun, red in bits 0-1, green in 2-3, blue in 4-5.
  [[nodiscard]] std::uint32_t colour(std::uint8_t ink_write) const;

  // ---- the timer (D33): on the PPI's port A, written by any OUT while it is selected ----
  void write_timer(std::uint16_t port, std::uint8_t port_a);
  // Channel 2 counts HSYNCs from the CRTC's cursor: while its output is low the two- and four-colour modes take their
  // colours from the next set.
  void cursor(bool on) {
    if (on != cursor_) {
      cursor_ = on;
      timer_.gate(kBandChannel, on);
    }
  }
  void hsync_falls() { timer_.clock(kBandChannel); }
  [[nodiscard]] bool second_colours() const { return band_programmed_ && !timer_.output(kBandChannel); }

  // ---- the clock (D19): its bus on the PPI's port A, its strobes on port C's bits 0 (R/W), 1 (AS) and 2 (DS) ----
  void clock_strobes(int port_c, int port_a);
  [[nodiscard]] bool clock_drives_port_a() const { return clock_selected() && (strobes_ & 0x05) == 0x05; }
  std::uint8_t read_clock() { return clock_.read(); }
  void advance_clock(int microseconds) { clock_.advance(microseconds); }

private:
  static constexpr int kBandChannel = 2;
  [[nodiscard]] std::size_t register_of(int section) const {
    return mapper_on() ? static_cast<std::size_t>(section) : 0;
  }

  std::vector<std::uint8_t> colour_rom_;
  std::uint8_t extend_ = 0;
  std::array<std::uint8_t, 4> registers_{};  // as written, without bits 7 and 6
  devices::I8253 timer_;
  bool cursor_ = false;
  bool band_programmed_ = false;
  devices::Mc146818 clock_;
  int strobes_ = 0;
};

} // namespace vitrine::cores::cpc

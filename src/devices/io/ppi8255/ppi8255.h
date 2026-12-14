// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// The Intel 8255 programmable peripheral interface in mode 0: three 8-bit ports (C as two nibbles),
// each input or output by the control word, port C's bits set and reset one at a time. Port A group
// mode 2 (the bidirectional bus the Sord M5's FD-5 uses) is modelled too: OBF#/IBF in port C's
// bit 7/5, the host's ACK#/STB# pulses (`ack_output`/`strobe_input`), and the input latch read
// from port A. What hangs off the ports is the machine's, through `Listener`:
//
//   void ppi_port_a_output(int value);       // port A written while an output (the CPC's PSG bus)
//   int ppi_port_a_input();                  // port A's pins as an input
//   int ppi_port_b_input();                  // port B's pins
//   void ppi_port_b_output(int value);       // optional: port B written while an output
//   void ppi_port_c_output(int latch, bool lower_out, bool upper_out);  // port C's latch changed
//   int ppi_port_c_pins();                   // port C's pins where they are inputs
//
// `asic_quirks`: the Plus range's AMS40489 emulates the PPI in its ASIC, with differences programs
// detect it by (ACCC p. 295, Kevin Thacker's asicppi): a mode write leaves port C alone, port B reads
// its inputs whatever its direction, port C reads back its latch, and the control port answers a read.
template <class Listener>
class Ppi8255 {
public:
  explicit Ppi8255(Listener& l) : l_(l) { reset(); }

  bool asic_quirks = false;

  // The CPC's decode: bits 9-8 of the address pick the port; bit 11 low selects the chip.
  [[nodiscard]] int read(int function) {
    switch (function & 3) {
    case 0:
      if (mode_two()) {
        ibf_ = false; // reading port A empties the input buffer
        return input_latch_;
      }
      return port_a_in();
    case 1: return port_b_in();
    case 2: return port_c_in();
    default: return asic_quirks ? (dir_a_input() ? port_a_in() : 0) : 0;
    }
  }
  void write(int function, int value) {
    switch (function & 3) {
    case 0:
      regs_[0] = static_cast<std::uint8_t>(value);
      if (mode_two()) {
        obf_ = false; // the output buffer is full until the peripheral's ACK# pulse
      }
      if (!dir_a_input()) {
        l_.ppi_port_a_output(value);
      }
      break;
    case 1:
      regs_[1] = static_cast<std::uint8_t>(value);
      if (!dir_b_input()) {
        if constexpr (requires(Listener& listener) { listener.ppi_port_b_output(0); }) {
          l_.ppi_port_b_output(regs_[1]);
        }
      }
      break;
    case 2:
      regs_[2] = static_cast<std::uint8_t>(value);
      l_.ppi_port_c_output(regs_[2], !dir_cl_input(), !dir_cu_input());
      break;
    default: write_control(value); break;
    }
  }

  // Port A group mode 2: the peripheral's ACK# and STB# pulses, and the external status pins.
  // `strobe_input` latches a peripheral byte into port A's input buffer and raises IBF;
  // `ack_output` answers the machine's port A write and clears OBF#.
  void strobe_input(int data) {
    input_latch_ = static_cast<std::uint8_t>(data);
    ibf_ = true;
  }
  void ack_output() { obf_ = true; }
  [[nodiscard]] bool mode_two() const { return mode_set_ && (regs_[3] & 0x40) != 0; }
  [[nodiscard]] bool output_full() const { return !obf_; }
  [[nodiscard]] bool input_full() const { return ibf_; }
  [[nodiscard]] std::uint8_t port_b_latch() const { return regs_[1]; }

  // The bus the port A latch presents, or the pulled-up &FF of an undriven bus when it is an input
  // (Arnold's psg test).
  [[nodiscard]] int port_a_bus() const { return dir_a_input() ? 0xFF : regs_[0]; }
  [[nodiscard]] std::uint8_t port_c_latch() const { return regs_[2]; }
  [[nodiscard]] bool dir_a_input() const { return (regs_[3] & 0x10) != 0; }
  [[nodiscard]] bool dir_b_input() const { return (regs_[3] & 0x02) != 0; }
  [[nodiscard]] bool dir_cl_input() const { return (regs_[3] & 0x01) != 0; }
  [[nodiscard]] bool dir_cu_input() const { return (regs_[3] & 0x08) != 0; }

  void reset() {
    regs_.fill(0xFF);
    mode_set_ = false;
    obf_ = true;
    ibf_ = false;
    input_latch_ = 0;
  }

  void sync_state(emu::StateArchive& ar) {
    ar.section("ppi8255", 2, [&] {
      ar.sync_array("regs", std::span(regs_));
      if (!ar.is_reading() || ar.section_version() >= 2) {
        ar.sync("mode_set", mode_set_);
        ar.sync("obf", obf_);
        ar.sync("ibf", ibf_);
        ar.sync("input_latch", input_latch_);
      } else {
        mode_set_ = (regs_[3] & 0x80) != 0;
        obf_ = true;
        ibf_ = false;
        input_latch_ = 0;
      }
    });
  }

private:
  void write_control(int data) {
    if ((data & 0x80) != 0) {
      // a mode word: every port to 0 (not port C on the ASIC)
      regs_[3] = static_cast<std::uint8_t>(data);
      regs_[0] = 0;
      regs_[1] = 0;
      if (!asic_quirks) {
        regs_[2] = 0;
      }
      mode_set_ = true;
      if (mode_two()) {
        obf_ = true;
        ibf_ = false;
        input_latch_ = 0;
      }
      return;
    }
    // bit set/reset on port C
    const int mask = 1 << ((data >> 1) & 7);
    regs_[2] = static_cast<std::uint8_t>((data & 1) != 0 ? regs_[2] | mask : regs_[2] & ~mask);
    l_.ppi_port_c_output(regs_[2], !dir_cl_input(), !dir_cu_input());
  }

  [[nodiscard]] int port_a_in() { return dir_a_input() ? l_.ppi_port_a_input() : regs_[0]; }
  [[nodiscard]] int port_b_in() { return dir_b_input() || asic_quirks ? l_.ppi_port_b_input() : regs_[1]; }
  [[nodiscard]] int port_c_in() {
    if (asic_quirks) {
      return regs_[2];
    }
    if (mode_two()) {
      // PC7 OBF# and PC5 IBF are the handshake status; PC0-2 are the lower nibble's pins; the
      // ACK#/STB# input pins (PC6/PC4) read low here, as the FD-5's software expects them to.
      const int pins = dir_cl_input() ? (l_.ppi_port_c_pins() & 0x07) : (regs_[2] & 0x07);
      return (obf_ ? 0x80 : 0) | (ibf_ ? 0x20 : 0) | pins;
    }
    int in_mask = (dir_cu_input() ? 0xF0 : 0) | (dir_cl_input() ? 0x0F : 0);
    return (regs_[2] & ~in_mask) | (l_.ppi_port_c_pins() & in_mask);
  }

  Listener& l_;
  std::array<std::uint8_t, 4> regs_{};
  bool mode_set_ = false;    // a mode control word has been written since reset
  bool obf_ = true;          // mode 2: OBF# inactive
  bool ibf_ = false;         // mode 2: input buffer full
  std::uint8_t input_latch_ = 0;
};

} // namespace vitrine::devices

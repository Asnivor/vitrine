// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Sandro Ronco
// Derived from: MAME @ db241df3f0 src/devices/machine/lh5810.cpp (`lh5810_device`)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Sharp's LH5810 (and LH5811) input/output port chip, the LH5801's companion (README.md): ports A and B of eight
// lines each with a direction register, eight outputs of port C, an interrupt mask and flags, and a serial sender
// whose output is one of two tones by the bit (the PC-1500's cassette). The machine gives the ports' inputs when it
// reads, asks for the interrupt line's level, and tells the chip how many machine cycles have passed.
class Lh5810 final {
public:
  enum Register : int {
    kReset = 4,
    kU = 5,   // serial: received byte
    kL = 6,   // serial: byte to send
    kF = 7,   // serial: the two modulation clocks
    kOpc = 8, // port C
    kG = 9,   // serial: the clocks' control
    kMsk = 10,
    kIf = 11,
    kDda = 12,
    kDdb = 13,
    kOpa = 14,
    kOpb = 15,
  };

  static constexpr std::uint8_t kSent = 0x08;    // IF: the sender is free
  static constexpr std::uint8_t kToneOut = 0x40; // F: the tones reach the output
  static constexpr int kFrameBits = 11;          // a start bit, eight bits, two stop bits

  void reset() {
    reg_ = {};
    reg_[kIf] = kSent;
    bits_left_ = 0;
    waiting_ = false;
  }

  // The serial sender and the tones' clock, by the machine cycles that have passed. The bits change where the bit
  // rate's divider turns over, which is the same divider that makes the tones: so a bit always holds whole periods of
  // its tone, and a byte written to L waits for the next turn before its start bit.
  void advance(int cycles) {
    const int shift = 5 + (reg_[kG] & 7); // the bit rate: G's low bits choose 1/32 to 1/4096 of the clock
    const std::uint32_t before = clock_ >> shift;
    clock_ += static_cast<std::uint32_t>(cycles);
    for (std::uint32_t turns = (clock_ >> shift) - before; turns > 0 && bits_left_ > 0; --turns) {
      if (waiting_) {
        waiting_ = false; // the start bit begins
        continue;
      }
      shift_ >>= 1;
      if (--bits_left_ == 0) {
        reg_[kIf] |= kSent;
      }
    }
  }
  // The serial output pin: the tone of the bit being sent (a 1 when nothing is), where F lets it out. F's low three
  // bits are the divider of a 1's tone, the next three of a 0's: 1/64 to 1/1024 of the clock.
  [[nodiscard]] bool serial_out() const {
    if ((reg_[kF] & kToneOut) == 0) {
      return false;
    }
    const bool one = bits_left_ == 0 || waiting_ || (shift_ & 1) != 0;
    const int choice = std::min((one ? reg_[kF] : reg_[kF] >> 3) & 7, 4);
    return (clock_ >> (5 + choice) & 1) != 0; // half a period of the clock / 64 is 32 cycles
  }
  [[nodiscard]] bool sending() const { return bits_left_ > 0; }
  // The bit rate's clock as a level, which a program reads in the mask register's top bit to time what it hears on a
  // tape: the PC-1500 counts a tone's edges in one period of it.
  [[nodiscard]] bool bit_clock() const { return ((clock_ - clock_start_) >> (4 + (reg_[kG] & 7)) & 1) != 0; }

  [[nodiscard]] std::uint8_t read(int address, std::uint8_t a_in, std::uint8_t b_in) {
    const int reg = address & 0x0F;
    switch (reg) {
    case kIf:
      return static_cast<std::uint8_t>((reg_[kIf] & 0xFD) | (pb7(b_in) ? 2 : 0));
    case kMsk: // the interrupt line, PB7 and the serial clock are read with the mask
      return static_cast<std::uint8_t>((reg_[kMsk] & 0x0F) | (interrupt(b_in) ? 0x10 : 0) | (pb7(b_in) ? 0x20 : 0) |
                                       (bit_clock() ? 0x80 : 0));
    case kOpa:
      return static_cast<std::uint8_t>((reg_[kOpa] & reg_[kDda]) | (a_in & ~reg_[kDda]));
    case kOpb:
      return static_cast<std::uint8_t>((reg_[kOpb] & reg_[kDdb]) | (b_in & ~reg_[kDdb]));
    case kU:
    case kL:
    case kF:
    case kOpc:
    case kG:
    case kDda:
    case kDdb:
      return reg_[static_cast<std::size_t>(reg)];
    default:
      return 0;
    }
  }

  void write(int address, std::uint8_t value) {
    const int reg = address & 0x0F;
    switch (reg) {
    case kReset: // any write starts the bit clock again from its low half: a program does so at an edge of a tape's
                 // tone
      clock_start_ = clock_;
      break;
    case kU: // writing U takes the "received" flag away
      reg_[kIf] &= 0xFB;
      reg_[kU] = value;
      break;
    case kL: // and writing L the "sent" flag: the byte goes out, the lowest bit first after a start bit
      reg_[kIf] &= static_cast<std::uint8_t>(~kSent);
      reg_[kL] = value;
      shift_ = static_cast<std::uint16_t>(value << 1 | 0x600);
      bits_left_ = kFrameBits;
      waiting_ = true;
      break;
    case kMsk:
      reg_[kMsk] = value & 0x0F;
      break;
    case kIf: // only the two lowest flags can be written
      reg_[kIf] = static_cast<std::uint8_t>((reg_[kIf] & 0xFC) | (value & 0x03));
      break;
    case kOpa:
      reg_[kOpa] = static_cast<std::uint8_t>((value & reg_[kDda]) | (reg_[kOpa] & ~reg_[kDda]));
      break;
    case kOpb:
      reg_[kOpb] = static_cast<std::uint8_t>((value & reg_[kDdb]) | (reg_[kOpb] & ~reg_[kDdb]));
      break;
    case kF:
    case kOpc:
    case kG:
    case kDda:
    case kDdb:
      reg_[static_cast<std::size_t>(reg)] = value;
      break;
    default:
      break;
    }
  }

  // The pins: a line that is an input reads as high from outside.
  [[nodiscard]] std::uint8_t port_a() const { return static_cast<std::uint8_t>(reg_[kOpa] | ~reg_[kDda]); }
  [[nodiscard]] std::uint8_t port_b() const { return static_cast<std::uint8_t>(reg_[kOpb] | ~reg_[kDdb]); }
  [[nodiscard]] std::uint8_t port_c() const { return reg_[kOpc]; }
  [[nodiscard]] std::uint8_t reg(int number) const { return reg_[static_cast<std::size_t>(number & 0x0F)]; }

  // The INT pin: PB7 as an input, or one of the other flags, where the mask lets it through.
  [[nodiscard]] bool interrupt(std::uint8_t b_in) const {
    return (pb7(b_in) && (reg_[kMsk] & 0x02) != 0) || (reg_[kIf] & reg_[kMsk] & 0x0D) != 0;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("lh5810", 1, [&] {
      archive.sync_array("reg", std::span(reg_));
      archive.sync("clock", clock_);
      archive.sync("clock_start", clock_start_);
      archive.sync("shift", shift_);
      archive.sync("bits_left", bits_left_);
      archive.sync("waiting", waiting_);
    });
  }

private:
  [[nodiscard]] bool pb7(std::uint8_t b_in) const { return (b_in & ~reg_[kDdb] & 0x80) != 0; }

  std::array<std::uint8_t, 16> reg_{};
  std::uint32_t clock_ = 0;       // machine cycles, for the tones
  std::uint32_t clock_start_ = 0; // when the bit clock was last started again
  std::uint16_t shift_ = 0;       // the frame being sent
  int bits_left_ = 0;
  bool waiting_ = false; // a byte is in L and its start bit has not begun
};

} // namespace vitrine::devices

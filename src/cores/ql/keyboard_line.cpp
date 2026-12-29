// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ql/keyboard_line.h"

#include <bit>

namespace vitrine::cores::ql {
namespace {

// The 6850's control register.
constexpr std::uint8_t kDivider = 0x03;
constexpr std::uint8_t kMasterReset = 0x03;
constexpr std::uint8_t kTransmitControl = 0x60;
constexpr std::uint8_t kRtsHigh = 0x40;

// The keyboard's frame: a start bit, eight data bits, odd parity and a stop bit. It clocks one pulse more for a byte that
// it takes, with the data line low to acknowledge it.
constexpr int kFrameBits = 11;
constexpr int kByteAndParity = 9;
constexpr int kRest = 25; // a millisecond between bytes

std::uint32_t frame_of(std::uint8_t value) {
  const std::uint32_t parity = (std::popcount(value) & 1) == 0 ? 1 : 0;
  return static_cast<std::uint32_t>(value) << 1 | parity << 9 | 1u << 10;
}

} // namespace

void KeyboardLine::power_on() {
  acia_.power_on();
  keyboard.power_on();
  mode_ = Mode::kIdle;
  transmit_line_ = keyboard_line_ = true;
  transmit_bits_ = bits_ = 0;
  rest_ = 0;
  clock_ = acia_clock_ = true;
  acia_.set_cts(false);
}

bool KeyboardLine::acia_holds_clock() const { return (acia_.control() & kTransmitControl) != kRtsHigh; }

void KeyboardLine::write(int reg, std::uint8_t value) {
  acia_.write(reg, value);
  if ((reg & 1) == 0) {
    if ((value & kDivider) == kMasterReset) {
      transmit_bits_ = 0;
      transmit_line_ = true;
    }
    look_at_acia_clock();
  }
}

// Both of the 6850's clocks are the keyboard's, unless RTS holds them low.
void KeyboardLine::look_at_acia_clock() {
  const bool level = clock_ && !acia_holds_clock();
  if (level == acia_clock_) {
    return;
  }
  acia_clock_ = level;
  if (level) {
    // The receiver hears nothing of what the 6850 sends itself.
    acia_.receive_bit(keyboard_line_ || !transmit_line_);
    return;
  }
  if (transmit_bits_ > 0) {
    transmit_line_ = (transmit_ & 1) != 0;
    transmit_ >>= 1;
    --transmit_bits_;
    return;
  }
  transmit_line_ = true;
  if (acia_.transmit_ready()) {
    transmit_ = frame_of(acia_.transmit()); // the start bit goes out a clock later
    transmit_bits_ = kFrameBits;
  }
}

void KeyboardLine::set_clock(bool high) {
  clock_ = high;
  acia_.set_cts(!high);
  look_at_acia_clock();
}

void KeyboardLine::half_clock() {
  keyboard.advance(kHalfClockMicroseconds);
  if (!clock_) {
    set_clock(true);
    if (mode_ == Mode::kReceive) {
      // The computer changes the line as the clock falls, so it holds the bit now.
      if (bits_ > 1) {
        shift_ |= (transmit_line_ ? 1u : 0u) << (kFrameBits - bits_);
      }
    }
    if (--bits_ == 0) {
      if (mode_ == Mode::kReceive) {
        const auto value = static_cast<std::uint8_t>(shift_);
        if ((std::popcount(shift_ & ((1u << kByteAndParity) - 1)) & 1) != 0) {
          keyboard.receive(value);
        }
      }
      keyboard_line_ = true;
      mode_ = Mode::kIdle;
      rest_ = kRest;
    }
    return;
  }
  if (mode_ == Mode::kIdle) {
    if (rest_ > 0) {
      --rest_;
      return;
    }
    if (!transmit_line_) {
      mode_ = Mode::kReceive;
      shift_ = 0;
    } else if (keyboard.has_byte()) {
      mode_ = Mode::kSend;
      shift_ = frame_of(keyboard.take_byte());
    } else {
      return;
    }
    bits_ = kFrameBits;
  }
  if (mode_ == Mode::kSend) {
    keyboard_line_ = (shift_ & 1) != 0;
    shift_ >>= 1;
  } else if (bits_ == 1) {
    keyboard_line_ = false;
  }
  set_clock(false);
}

void KeyboardLine::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard_line", 1, [&] {
    keyboard.sync_state(archive);
    acia_.sync_state(archive);
    archive.sync("phase", phase_);
    archive.sync("mode", mode_);
    archive.sync("clock", clock_);
    archive.sync("acia_clock", acia_clock_);
    archive.sync("transmit_line", transmit_line_);
    archive.sync("keyboard_line", keyboard_line_);
    archive.sync("bits", bits_);
    archive.sync("shift", shift_);
    archive.sync("rest", rest_);
    archive.sync("transmit", transmit_);
    archive.sync("transmit_bits", transmit_bits_);
  });
}

} // namespace vitrine::cores::ql

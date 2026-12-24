// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace vitrine::devices {

// Intel's 8256AH MUART: a serial port, two parallel ports, five 8-bit timers and an interrupt controller with eight
// levels in one chip. The Philips :YES is built on it. Written from Intel's data sheet and its application note AP-153.
//
// Time is in clocks of the chip's CLK pin, counted from any moment that the machine likes. The machine calls run_to()
// before it touches anything here, and again at next_event().
class I8256 {
public:
  static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();
  static constexpr std::size_t kTimers = 5;

  enum Register : std::uint8_t {
    kCommand1,
    kCommand2,
    kCommand3,
    kMode,
    kPort1Control, // a set bit makes the pin an output
    kInterruptEnable,
    kInterruptAddress, // written: the interrupts to disable
    kData,
    kPort1,
    kPort2,
    kTimer1,
    kStatus = 0x0F,
  };

  // The interrupt levels, the most urgent first.
  enum Level : std::uint8_t {
    kLevelTimer1,
    kLevelTimer2, // or port 1's pin 7
    kLevelExternal,
    kLevelTimer3,
    kLevelReceived,
    kLevelTransmitted,
    kLevelTimer4,
    kLevelTimer5, // or port 2's handshake
  };

  void reset();

  [[nodiscard]] std::uint8_t read(int index);
  void write(int index, std::uint8_t value);

  void run_to(std::int64_t now);
  // When something changes on its own that would interrupt.
  [[nodiscard]] std::int64_t next_event() const;

  // ---- interrupts ----
  [[nodiscard]] bool interrupt() const { return next_level() >= 0; }
  // INTA: the vector, for an 8086.
  [[nodiscard]] std::uint8_t acknowledge();
  void set_external_interrupt(bool level);

  // ---- the parallel ports ----
  // What the machine drives port 1's pins with. Pins 2 and 3 are the counting inputs of timers 2 and 3.
  void set_port1_input(std::uint8_t pins);
  // The levels on the pins: an output's from the chip, an input's from outside.
  [[nodiscard]] std::uint8_t port1_pins() const {
    return static_cast<std::uint8_t>((port1_latch_ & port1_control_) | (port1_input_ & ~port1_control_));
  }
  void set_port2_input(std::uint8_t pins) { port2_input_ = pins; }
  [[nodiscard]] std::uint8_t port2_output() const { return port2_latch_; }

  // ---- the serial port, a character at a time ----
  void receive(std::uint8_t value);
  // The character that has just gone out, or -1.
  [[nodiscard]] int take_sent();
  // Clocks for a bit, or 0 while the rate comes from a pin.
  [[nodiscard]] std::int64_t clocks_per_bit() const;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint8_t kFastTimers = 0x01; // command 1: the timers count at 1 kHz with it set, 16 without
  static constexpr std::uint8_t k8086 = 0x02;
  static constexpr std::uint8_t kPinInterrupt = 0x04;
  static constexpr std::uint8_t kSet = 0x80; // command 3: the other bits are to be set, not cleared
  static constexpr std::uint8_t kReceive = 0x40;
  static constexpr std::uint8_t kNested = 0x10;
  static constexpr std::uint8_t kEndOfInterrupt = 0x08;
  static constexpr std::uint8_t kReset = 0x01;
  static constexpr std::uint8_t kCount2 = 0x08; // mode: timer 2 counts its pin
  static constexpr std::uint8_t kCount3 = 0x10;
  static constexpr std::uint8_t kCascade24 = 0x40;
  static constexpr std::uint8_t kCascade35 = 0x80;
  static constexpr std::uint8_t kHasReceived = 0x40; // status
  static constexpr std::uint8_t kBufferEmpty = 0x20;
  static constexpr std::uint8_t kTransmitterEmpty = 0x10;
  static constexpr std::uint8_t kOverrun = 0x02;

  void soft_reset();
  [[nodiscard]] std::int64_t clocks_per_count() const;
  [[nodiscard]] int prescaler() const;
  [[nodiscard]] bool counts_time(std::size_t timer) const;
  void count(std::size_t timer);
  void request(Level level);
  [[nodiscard]] int next_level() const;
  void begin_sending();
  [[nodiscard]] std::int64_t clocks_per_character() const;

  std::array<std::uint8_t, 3> commands_{};
  std::uint8_t mode_ = 0;
  std::uint8_t port1_control_ = 0;
  std::uint8_t port1_latch_ = 0xFF;
  std::uint8_t port1_input_ = 0xFF;
  std::uint8_t port2_latch_ = 0xFF;
  std::uint8_t port2_input_ = 0xFF;
  std::array<std::uint8_t, kTimers> timers_{};
  std::uint8_t enabled_ = 0;
  std::uint8_t requested_ = 0;
  std::uint8_t in_service_ = 0;
  bool external_ = false;

  std::uint8_t status_ = kBufferEmpty | kTransmitterEmpty;
  std::uint8_t received_ = 0;
  std::uint8_t buffer_ = 0;
  std::uint8_t shifted_ = 0;
  int sent_ = -1;

  std::int64_t now_ = 0;
  std::int64_t next_count_ = 0;
  std::int64_t sent_at_ = kNever;
};

} // namespace vitrine::devices

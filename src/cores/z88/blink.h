// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <utility>

namespace vitrine::cores::z88 {

inline constexpr int kClockHz = 3'276'800; // 9.8304 MHz / 3

// The Z88's gate array, "Blink" (NEC uPD65031): the bank registers, the real-time clock, the keyboard's columns, the
// interrupts, the serial interface, the loudspeaker, the pulses that program an EPROM and the addresses the LCD is
// drawn from. It also stops the processor: in a snooze (a read of the keyboard that waits for a key) and in coma
// (HALT), from which a key or an enabled interrupt wakes it.
//
// Written from the Z88 Developers' Notes (chapters 25, 26 and 34).
class Blink {
public:
  enum class Power : std::uint8_t { Awake, Snooze, Coma };

  // What the chip's pins reach. All of them must be set.
  struct Pins {
    std::function<std::uint8_t(std::uint8_t)> keys; // the columns (0: down) of the rows whose bit is 0
    std::function<void(bool)> speaker;
    std::function<void(std::uint8_t)> sent; // a byte has left by the serial port
  };

  explicit Blink(Pins pins) : pins_(std::move(pins)) {}

  void power_on();
  void reset(); // the clock runs on

  // `port` has the row or the high bits of a register in its upper half (A8 to A15).
  [[nodiscard]] std::uint8_t read(std::uint16_t port);
  void write(std::uint16_t port, std::uint8_t value);

  // One processor cycle.
  void tick() {
    if (--clock_left_ == 0) {
      clock_left_ = kCyclesPer5Ms;
      five_milliseconds();
    }
    if (tone_ && --tone_left_ == 0) {
      tone_left_ = kToneHalfPeriod;
      tone_level_ = !tone_level_;
      pins_.speaker(tone_level_);
    }
    if (sending_ && power_ != Power::Coma) {
      send_step();
    }
  }

  [[nodiscard]] Power power() const { return power_; }
  // HALT stops the clock of everything but the LCD and the real-time clock. `rows` is what the processor leaves on the
  // upper address lines meanwhile, its I register: the keys that can wake it.
  void enter_coma(std::uint8_t rows);
  // The keys have moved: a machine that waits for one wakes.
  void keys_moved();
  [[nodiscard]] bool interrupt() const { return interrupt_; }

  [[nodiscard]] std::uint8_t bank(int segment) const { return banks_[static_cast<std::size_t>(segment)]; }
  [[nodiscard]] bool ram_at_zero() const { return (command_ & kRamAtZero) != 0; }
  [[nodiscard]] bool lcd_on() const { return (command_ & kLcdOn) != 0; }
  [[nodiscard]] bool vpp() const { return (command_ & kVppOn) != 0; }

  // Writing to slot 3 blows its EPROM instead: with what signals (the low six bits of EPR), and for how long the
  // processor is held.
  [[nodiscard]] bool programming() const {
    return (command_ & (kVppOn | kProgram | kLcdOn)) == (kVppOn | kProgram);
  }
  [[nodiscard]] std::uint8_t program_signals() const { return static_cast<std::uint8_t>(program_ & 0x3F); }
  [[nodiscard]] int program_cycles() const;

  // Where the LCD's fonts and its screen are, as physical addresses.
  struct ScreenFiles {
    std::uint32_t lores0, lores1, hires0, hires1, screen;
  };
  [[nodiscard]] ScreenFiles screen_files() const;
  [[nodiscard]] bool flash() const { return flash_; }

  void set_flap(bool open);

  // ---- the serial port's other end ----
  [[nodiscard]] bool ready_to_receive() const; // its RTS
  void receive(std::uint8_t value);
  void set_clear_to_send(bool on);
  void set_carrier(bool on);

  // The real-time clock's counters, for the memory a battery keeps.
  static constexpr std::size_t kClockBytes = 5;
  using ClockCounters = std::array<std::uint8_t, kClockBytes>;
  [[nodiscard]] const ClockCounters& clock_counters() const { return time_; }
  void set_clock_counters(const ClockCounters& counters) { time_ = counters; }

  void sync_state(emu::StateArchive& archive);

private:
  // COM, port B0
  static constexpr std::uint8_t kSpeakerRun = 0x80;
  static constexpr std::uint8_t kSpeakerBit = 0x40;
  static constexpr std::uint8_t kOverprogram = 0x20;
  static constexpr std::uint8_t kResetClock = 0x10;
  static constexpr std::uint8_t kProgram = 0x08;
  static constexpr std::uint8_t kRamAtZero = 0x04;
  static constexpr std::uint8_t kVppOn = 0x02;
  static constexpr std::uint8_t kLcdOn = 0x01;

  static constexpr int kCyclesPer5Ms = kClockHz / 200;
  static constexpr int kToneHalfPeriod = kClockHz / 6400; // 3200 Hz

  void five_milliseconds();
  void advance_clock();
  void update_interrupt();
  void update_speaker();
  void send_step();
  void load_transmitter();
  void set_line(bool level);

  Pins pins_;
  Power power_ = Power::Awake;
  bool interrupt_ = false;
  std::uint8_t waiting_rows_ = 0; // the rows a stopped processor leaves on the keyboard

  std::array<std::uint8_t, 4> banks_{};
  std::array<std::uint16_t, 5> screen_{}; // PB0 to PB3 and SBR
  std::uint8_t command_ = 0;
  std::uint8_t enabled_ = 0;  // INT
  std::uint8_t status_ = 0;   // STA: what is latched, and the flap
  std::uint8_t program_ = 0;  // EPR

  ClockCounters time_{};
  std::uint8_t clock_status_ = 0; // TSTA
  std::uint8_t clock_mask_ = 0;   // TMK
  int clock_left_ = kCyclesPer5Ms;
  int flash_left_ = 0;
  bool flash_ = false;

  bool tone_ = false;
  bool tone_level_ = false;
  int tone_left_ = kToneHalfPeriod;

  std::uint8_t receive_control_ = 0;
  std::uint8_t transmit_control_ = 0;
  std::uint8_t serial_mask_ = 0;
  std::uint8_t serial_status_ = 0;
  std::uint8_t received_ = 0;
  std::uint8_t received_next_ = 0;
  std::uint16_t transmit_data_ = 0;
  bool transmit_full_ = false;
  bool sending_ = false;
  std::uint16_t shift_ = 0;
  int shift_bits_ = 0;
  int bit_left_ = 0; // of the crystal's cycles, three to a processor's
  std::uint8_t sending_byte_ = 0;
  bool line_ = true;
};

} // namespace vitrine::cores::z88

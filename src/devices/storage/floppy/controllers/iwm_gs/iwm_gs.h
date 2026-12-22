// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Olivier Galibert
// Derived from: MAME src/devices/machine/iwm.cpp, iwm.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// Apple's Integrated Woz Machine: the Disk II controller on one chip, with its 16 addresses that each set or clear a
// line (four phases, motor, drive, L6 and L7), and four modes the Disk II lacked: asynchronous handshaking, 2 us cells,
// a latched data register and a one-second motor delay.
//
// Time is in clocks of twice the chip's own FCLK (14.318 MHz for the usual 7.159 MHz), and only moves when the machine
// calls sync() or an access. Synchronous writing is clocked by the bus's Q3 instead of FCLK, which is not steady on an
// Apple II (its lines have a long cycle), so Host counts it. Host also is what hangs on the drive port:
//
//   bool iwm_next_flux(std::uint64_t from, std::uint64_t to, std::uint64_t& at); // the first transition in (from, to]
//   void iwm_write_bit(std::uint64_t time, bool transition);  // one bit cell written
//   void iwm_write_end(std::uint64_t time);
//   bool iwm_sense(std::uint64_t time);                       // the sense (write protect) line
//   void iwm_phases(std::uint8_t phases, std::uint64_t time);
//   void iwm_enable(int drive, std::uint64_t time);           // 0 (neither), 1 or 2
//   std::uint64_t iwm_q3_count(std::uint64_t time);           // Q3 clocks up to a time
//   std::uint64_t iwm_q3_time(std::uint64_t count);           // when that count is reached
template <class Host>
class IwmGs {
public:
  explicit IwmGs(Host& host) : host_(host) {}

  void reset(std::uint64_t time);
  // An access to one of the 16 addresses.
  std::uint8_t read(int address, std::uint64_t time);
  void write(int address, std::uint8_t value, std::uint64_t time);
  // What a read would return now, without moving a line.
  [[nodiscard]] std::uint8_t peek(std::uint64_t time);
  void sync(std::uint64_t time);

  [[nodiscard]] std::uint8_t mode() const { return mode_; }
  [[nodiscard]] std::uint8_t phases() const { return phases_; }
  [[nodiscard]] bool fast() const { return (mode_ & kFast) != 0; } // 2 us cells
  [[nodiscard]] bool writing() const { return direction_ == Direction::Write; }
  // The drive whose enable line is low: 0 is neither.
  [[nodiscard]] int enabled_drive() const { return enabled_drive_; }

  void sync_state(emu::StateArchive& archive);

private:
  // The mode register.
  static constexpr std::uint8_t kLatched = 0x01;
  static constexpr std::uint8_t kAsynchronous = 0x02;
  static constexpr std::uint8_t kNoTimer = 0x04;
  static constexpr std::uint8_t kFast = 0x08;
  static constexpr std::uint8_t kEightMegahertz = 0x10;
  // The lines above the phases.
  static constexpr std::uint8_t kMotor = 0x10;
  static constexpr std::uint8_t kSelect = 0x20;
  static constexpr std::uint8_t kL6 = 0x40;
  static constexpr std::uint8_t kL7 = 0x80;
  // The handshake register: the data register is free, and no underrun yet.
  static constexpr std::uint8_t kReady = 0x80;
  static constexpr std::uint8_t kNoUnderrun = 0x40;

  static constexpr std::uint64_t kMotorDelay = std::uint64_t{1} << 24; // 2^23 clocks of FCLK

  enum class Activity : std::uint8_t { Idle, Active, Delay };
  enum class Direction : std::uint8_t { Idle, Read, Write };
  enum class State : std::uint8_t { Idle, WindowOpen, WindowFlux, Load, Middle, End, Underrun };

  [[nodiscard]] bool synchronous() const { return (mode_ & kAsynchronous) == 0; }
  [[nodiscard]] std::uint64_t window() const;
  [[nodiscard]] std::uint64_t half_window() const;
  // The end of a half cell that starts at `time`, when writing.
  std::uint64_t after_half_cell(std::uint64_t time);
  void access(int address, std::uint8_t value, std::uint64_t time);
  void start_motor(std::uint64_t time);
  void stop_motor(std::uint64_t time);
  void begin_reading(std::uint64_t time);
  void begin_writing(std::uint64_t time);
  void update_enable(std::uint64_t time);
  void run_motor_delay(std::uint64_t time);
  void read_until(std::uint64_t time);
  void take_read_bit(bool one);
  void write_until(std::uint64_t time);
  [[nodiscard]] std::uint8_t selected_register(std::uint64_t time);

  Host& host_;
  std::uint64_t last_sync_ = 0;
  std::uint64_t next_change_ = 0;
  std::uint64_t sync_update_ = 0, async_update_ = 0; // when the data register changes by itself (0 = never)
  std::uint64_t motor_off_ = 0;                      // when the delay runs out
  Activity activity_ = Activity::Idle;
  Direction direction_ = Direction::Idle;
  State state_ = State::Idle;
  int enabled_drive_ = 0;
  std::uint8_t phases_ = 0;
  std::uint8_t lines_ = 0; // motor, select, L6 and L7, by the bits above
  std::uint8_t mode_ = 0;
  std::uint8_t data_ = 0;
  std::uint8_t handshake_ = 0xBF;
  std::uint8_t read_shift_ = 0, write_shift_ = 0;
  std::uint8_t write_bits_ = 0;
};

} // namespace vitrine::devices

#include "devices/storage/floppy/controllers/iwm_gs/iwm_gs.inl"

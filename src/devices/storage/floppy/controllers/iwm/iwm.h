// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Olivier Galibert
// Derived from: MAME src/devices/machine/iwm.cpp and iwm.h, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// What the IWM needs of the drive on its connector. Every time is the count of the IWM's own clock (FCLK) since the
// machine started. The calls come once a flux change, a register access or a cell written, never once a clock.
class IwmDrive {
public:
  static constexpr std::uint64_t kNever = ~std::uint64_t{0};

  virtual ~IwmDrive() = default;

  // The first flux change at or after `time`, or kNever.
  virtual std::uint64_t next_flux(std::uint64_t time) = 0;
  // The write gate opening, each cell while it is open (`flux`: with a reversal), and its closing.
  virtual void begin_write(std::uint64_t time) = 0;
  virtual void write_cell(std::uint64_t time, bool flux) = 0;
  virtual void end_write(std::uint64_t time) = 0;
  // The SENSE line (a 5.25" drive's write-protect switch; whatever a 3.5" drive's phase lines ask of it).
  virtual bool sense(std::uint64_t time) = 0;
  // The four phase lines, PH0 in bit 0.
  virtual void set_phases(std::uint64_t time, std::uint8_t phases) = 0;
  // The drive's /ENBL.
  virtual void set_enabled(std::uint64_t time, bool enabled) = 0;
};

// Apple's Integrated Woz Machine (343-0041): the disk controller of the Macintosh, the Apple IIc and the IIGS. See
// README.md. It holds no knowledge of the machine or of the drive.
//
// It is run lazily: a register access brings it up to the time given, reading the flux since the last.
class Iwm {
public:
  // The drives on /ENBL1 and /ENBL2; null for none. A machine that switches one line between drives changes the
  // connection as it does so.
  void connect(int select, IwmDrive* drive, std::uint64_t now);
  [[nodiscard]] IwmDrive* selected() const { return drives_[(lines_ & kSelect) != 0 ? 1 : 0]; }

  void reset(std::uint64_t now);

  // An access to one of the sixteen addresses: it sets or clears the line that the address names, then reads or
  // writes the register that Q6 and Q7 then select.
  std::uint8_t read(int address, std::uint64_t now);
  void write(int address, std::uint8_t value, std::uint64_t now);
  // A read without the access's effects (tools).
  [[nodiscard]] std::uint8_t peek(int address) const;

  // Brings the reading or writing up to `now`. A machine calls it before it changes the drive (its speed, its head,
  // its disk), and now and then so that the motor's off-timer runs out.
  void sync(std::uint64_t now);

  [[nodiscard]] std::uint8_t mode() const { return mode_; }
  [[nodiscard]] std::uint8_t phases() const { return phases_; }
  // Whether /ENBL1 or /ENBL2 is low.
  [[nodiscard]] bool enabled() const { return activity_ != Activity::kIdle; }
  [[nodiscard]] bool writing() const { return direction_ == Direction::kWrite; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Activity : std::uint8_t { kIdle, kActive, kDelay };
  enum class Direction : std::uint8_t { kNone, kRead, kWrite };
  enum class Step : std::uint8_t {
    kIdle,
    kReadNoEdge,    // no flux change yet in this window
    kReadEdge,      // one has come: the window ends half a window after it
    kWriteLoad,     // take the next byte
    kWriteMiddle,   // the middle of a cell, where a reversal goes
    kWriteEnd,      // its end
    kWriteUnderrun  // no byte came in time
  };

  // The state lines, by their address bits; the low four addresses' lines are the phases.
  static constexpr std::uint8_t kMotor = 0x10;
  static constexpr std::uint8_t kSelect = 0x20;
  static constexpr std::uint8_t kQ6 = 0x40;
  static constexpr std::uint8_t kQ7 = 0x80;
  // The mode register.
  static constexpr std::uint8_t kLatch = 0x01;
  static constexpr std::uint8_t kAsynchronous = 0x02;
  static constexpr std::uint8_t kNoTimer = 0x04;
  static constexpr std::uint8_t kFast = 0x08;
  static constexpr std::uint8_t kEightMegahertz = 0x10;
  // The write-handshake register.
  static constexpr std::uint8_t kBufferEmpty = 0x80;
  static constexpr std::uint8_t kNoUnderrun = 0x40;

  void access(int address, std::uint8_t value, std::uint64_t now);
  void update_lines(std::uint64_t now);
  void stop(std::uint64_t now);
  void run_read(std::uint64_t now);
  void run_write(std::uint64_t now);
  void end_write(std::uint64_t now);
  [[nodiscard]] std::uint8_t selected_register(bool sense) const;
  [[nodiscard]] bool synchronous() const { return (mode_ & kAsynchronous) == 0; }
  [[nodiscard]] unsigned window() const;
  [[nodiscard]] unsigned half_window() const;

  IwmDrive* drives_[2] = {nullptr, nullptr};

  Activity activity_ = Activity::kIdle;
  Direction direction_ = Direction::kNone;
  Step step_ = Step::kIdle;
  std::uint64_t time_ = 0;         // how far it has run
  std::uint64_t next_step_ = 0;    // when the step under way ends
  std::uint64_t sync_update_ = 0;  // when the data register takes the shift register (0: not due)
  std::uint64_t clear_due_ = 0;    // when a byte that was read clears (0: not due)
  std::uint64_t motor_off_ = 0;    // when the off-timer runs out
  std::uint8_t phases_ = 0;
  std::uint8_t lines_ = 0;
  std::uint8_t mode_ = 0;
  std::uint8_t data_ = 0;
  std::uint8_t handshake_ = 0xbf;
  std::uint8_t read_shift_ = 0;
  std::uint8_t write_shift_ = 0;
  std::uint8_t write_bits_ = 0;
  bool write_gate_ = false;
};

} // namespace vitrine::devices

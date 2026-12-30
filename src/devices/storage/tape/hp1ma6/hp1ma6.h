// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:F. Ulivi
// Derived from: MAME @ db241df3f0
//               src/devices/machine/1ma6.cpp and hp_dc100_tape.cpp (the controller's registers and states, the
// drive's speeds, its tachometer and holes, and the order in which bits are read and written)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew for Vitrine as one part
// that is stepped with the processor's clock, in whole numbers only, with savestates in Vitrine's archive.

#pragma once

#include "devices/storage/tape/formats/hti/hti_tape.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// The HP-85's tape unit: HP's 1MA6 controller chip and the drive for DC100 cartridges that it runs.
//
// The chip is two registers. The control register (write 0) names the track, powers the unit, starts and stops the
// motor, chooses its direction and speed (10 inches a second to read and write, 60 to search), and says whether to
// read, write data, write from a record's start or write a gap. The status register (read 0) says whether a
// cartridge is in and may be written, whether a hole, a gap or a tachometer tick (1/32 inch of tape) went past since
// it was last read, and whether the next byte is ready. The data register (1) is the byte read or to write. The
// HP-85's ROM does the rest: it counts ticks, looks for the gaps between records and moves every byte itself.
//
// The tape moves as the drive's servo makes it: a constant acceleration towards the speed asked for. Its place and
// speed are whole numbers (1/65536 of a tape unit a clock cycle), stepped by advance() after each instruction, so a
// run is the same on every host.
//
// Reading waits for the first 1 on the tape (a record's preamble is zeros and then a 1) and then gathers bytes, the
// high bit first. Writing data over a record waits for that 1 in the same way and then replaces what follows.
class Hp1ma6 {
public:
  using Position = HtiTape::Position;

  static constexpr Position kInsertedAt = 80 * HtiTape::kInch; // just past the holes at the tape's start
  static constexpr Position kTachTick = HtiTape::kInch / 32;

  // Of the status register.
  static constexpr std::uint8_t kCassetteIn = 0x01;
  static constexpr std::uint8_t kStall = 0x02;       // never: the tape doesn't jam
  static constexpr std::uint8_t kOverCurrent = 0x04; // nor this
  static constexpr std::uint8_t kWriteEnabled = 0x08;
  static constexpr std::uint8_t kHole = 0x10;
  static constexpr std::uint8_t kGap = 0x20;
  static constexpr std::uint8_t kTach = 0x40;
  static constexpr std::uint8_t kReady = 0x80;

  // Of the control register.
  static constexpr std::uint8_t kTrack = 0x01;
  static constexpr std::uint8_t kPowerUp = 0x02;
  static constexpr std::uint8_t kMotorOn = 0x04;
  static constexpr std::uint8_t kForward = 0x08;
  static constexpr std::uint8_t kFast = 0x10;
  static constexpr std::uint8_t kWriteData = 0x20;
  static constexpr std::uint8_t kWriteSync = 0x40;
  static constexpr std::uint8_t kWriteGap = 0x80;

  // `clock_hz` is the clock that advance() counts.
  explicit Hp1ma6(int clock_hz);

  // The machine's reset: the motor stops where the tape is.
  void reset();
  // Another cartridge, or none (nullptr). The machine keeps it; the unit writes to it.
  void insert(HtiTape* tape, bool write_protected);
  void set_write_protected(bool on) { write_protected_ = on; }
  // The same cartridge as a loaded state knows it: nothing of the unit changes, sync_state() follows.
  void reattach(HtiTape* tape) { tape_ = tape; }

  [[nodiscard]] std::uint8_t read(unsigned reg);
  void write(unsigned reg, std::uint8_t value);
  void advance(int cycles);

  // True once after the cartridge was written to or erased.
  [[nodiscard]] bool take_changed() {
    const bool changed = changed_;
    changed_ = false;
    return changed;
  }
  [[nodiscard]] bool moving() const { return running_; }
  [[nodiscard]] bool writing() const { return operation_ == Operation::Write || operation_ == Operation::Erase; }
  [[nodiscard]] Position position() const { return static_cast<Position>(place_ >> kFraction); }

  // After a state is loaded the machine inserts the state's cartridge again (the contents are its own to keep).
  void sync_state(emu::StateArchive& archive);

private:
  enum class Command : std::uint8_t {
    Idle,
    Stopping,
    Starting,
    ReadWaitSync,
    Read,
    WriteWaitSync,
    WritePreamble,
    Write,
    WriteGap,
    FastMove
  };
  enum class Operation : std::uint8_t { Idle, Read, Write, Erase };

  static constexpr int kFraction = 16;
  static constexpr Position kNowhere = -1;
  static constexpr Position kMinGap = kTachTick; // how much blank tape is a gap (MAME's guess)

  [[nodiscard]] bool moving_forward() const { return speed_ == 0 ? set_point_ >= 0 : speed_ > 0; }
  [[nodiscard]] std::int64_t speed_now() const { return speed_ < 0 ? -speed_ : speed_; }
  [[nodiscard]] unsigned track() const { return track_; }

  // ---- the controller ----
  void start_command(std::uint8_t control);
  void motion();           // the tape reached its speed, stopped, or crossed a speed that matters
  void bit_read(bool bit); // from the tape
  [[nodiscard]] bool bit_to_write();
  void load_write_byte();

  // ---- the drive ----
  void set_speed(std::int64_t set_point);
  void stop_tape();
  void set_operation(Operation operation);
  void stop_operation();
  void passed(Position before, Position now);
  void read_event();
  void write_event();
  void load_read_word(bool found);
  void store_written_word();
  [[nodiscard]] bool gap_reached() const;
  [[nodiscard]] bool word_valid() const;
  [[nodiscard]] HtiTape::Word word_being_read() const;

  const std::int64_t slow_;         // 10 inches a second
  const std::int64_t fast_;         // 60
  const std::int64_t go_;           // 2: slower than this, the tape counts as standing
  const std::int64_t acceleration_; // 1200 inches a second each second

  HtiTape* tape_ = nullptr;
  bool write_protected_ = false;
  bool changed_ = false;

  // the controller
  std::uint8_t data_ = 0;
  std::uint8_t status_ = 0;
  std::uint8_t control_ = 0;
  std::uint8_t shifter_ = 0;
  std::uint8_t shifter_bit_ = 0;
  Command command_ = Command::Idle;

  // the drive
  std::int64_t place_ = static_cast<std::int64_t>(kInsertedAt) << kFraction; // tape units and their fraction
  std::int64_t speed_ = 0;                                                   // a cycle, signed
  std::int64_t set_point_ = 0;
  bool running_ = false; // from the motor's start until the tape stands again
  std::uint8_t track_ = 0;
  Operation operation_ = Operation::Idle;
  Position read_word_ = kNowhere;  // where the word being read begins
  HtiTape::Word written_word_ = 0; // gathered so far
  std::int32_t bit_ = 0;           // of the word, 15 first when forwards
  Position word_place_ = kNowhere; // where the word being written, or the stretch being erased, begins
  Position next_bit_ = kNowhere;   // where the bit in hand ends
  bool bit_forward_ = true;        // the direction that end lies in
  Position gap_from_ = kNowhere;   // blank tape is counted from here
};

} // namespace vitrine::devices

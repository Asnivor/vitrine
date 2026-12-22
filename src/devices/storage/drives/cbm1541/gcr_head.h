// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/gcr_disk.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <memory>

namespace vitrine::devices {

// The 1541's mechanism and read/write electronics, as the 1541 family shares them (the 1571 adds a second head):
// the stepper, the disk turning under the head, the 10-bit SYNC detector, the byte counter and BYTE READY.
//
// - **The stepper:** its two phases one on from where they were move the head in half a track, one back move it
//   out; out past track 1 it knocks against the stop.
// - **The head** reads the half-track under it at the bit rate of the speed zone, 16 MHz / (4 x (16 - zone)):
//   the bits shift through a 10-bit register, a run of ten 1s is SYNC, and after a sync every eighth bit
//   completes a byte, with BYTE READY low for two microseconds. Writing, the byte given goes out a bit at a time.
class CbmGcrHead {
public:
  void power_on();

  // A disk in or out: either way its edge passes the write-protect sensor's light for a moment.
  void insert(std::shared_ptr<GcrDisk> disk);
  void eject();
  [[nodiscard]] const std::shared_ptr<GcrDisk>& disk() const { return disk_; }

  // The stepper's phases (0-3) as they now stand.
  void step(int phase);
  // The head used: 0, or 1 for a double-sided drive's second side (a single-sided disk has nothing there).
  void set_side(int side) { side_ = side; }

  // The disk turning for `clocks` ticks of the 16 MHz clock: with the motor on, a bit cell at a time at
  // `zone`'s rate, reading, or writing `write_byte`'s bits (taken as each byte begins).
  void rotate(int clocks, bool motor, int zone, bool write, std::uint8_t write_byte);

  // The write-protect sensor (true: no light through the write-enable notch): a protected disk's covered notch, or a
  // disk's edge passing as it goes in or out. The DOSes see a disk change by this line changing.
  [[nodiscard]] bool write_protect_sensed() const {
    return sensor_blocked_ > 0 || (disk_ && disk_->write_protected);
  }
  [[nodiscard]] bool sync() const { return sync_; }
  [[nodiscard]] bool byte_ready() const { return byte_ready_ > 0; }
  [[nodiscard]] std::uint8_t read_byte() const { return read_byte_; }
  [[nodiscard]] bool writing() const { return writing_; }
  [[nodiscard]] int half_track() const { return half_track_; }  // 0 is track 1
  [[nodiscard]] int side() const { return side_; }
  // the head moved this many half-tracks since the last call (for the drive's sounds), signed
  [[nodiscard]] int take_steps() {
    const int s = steps_;
    steps_ = 0;
    return s;
  }
  // the head hit the stop at track 1 since the last call
  [[nodiscard]] bool take_bump() {
    const bool b = bumped_;
    bumped_ = false;
    return b;
  }

  // (the keys inside the drive's own section)
  void sync_state(emu::StateArchive& ar);
  // the sensor's blocked time, a key added since (the drives sync it where their section's version has it)
  void sync_sensor_state(emu::StateArchive& ar) { ar.sync("sensor_blocked", sensor_blocked_); }

  // 16 MHz clocks the sensor stays dark as a disk goes in or comes out (a quarter of a second, as the 1551's)
  static constexpr int kSensorBlocked = 16 * 250'000;

private:
  [[nodiscard]] GcrDisk::Track* track();
  [[nodiscard]] std::uint32_t track_length(int half_track) const;

  std::shared_ptr<GcrDisk> disk_;
  int half_track_ = 34;  // track 18
  int last_phase_ = 2;
  int side_ = 0;
  int steps_ = 0;
  bool bumped_ = false;
  std::uint32_t bit_pos_ = 0;  // the head's place on the track
  int clock_ = 0;              // 16 MHz ticks toward the next bit cell
  std::uint16_t shift_ = 0;    // the read shift register (10 bits)
  int bit_count_ = 0;          // bits since the last byte (or sync)
  std::uint8_t write_shift_ = 0;
  bool sync_ = false;
  int byte_ready_ = 0;  // 16 MHz ticks BYTE READY stays low
  bool writing_ = false;
  std::uint8_t read_byte_ = 0xFF;
  int sensor_blocked_ = 0;  // 16 MHz clocks the write-protect sensor stays dark (a disk passing it)
};

} // namespace vitrine::devices

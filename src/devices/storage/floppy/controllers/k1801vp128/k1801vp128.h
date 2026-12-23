// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::devices {

// The 1801VP1-128 (К1801ВП1-128), the floppy controller of the Elektronika BK and its relatives. It knows no sectors or
// commands: it turns the disk's MFM into 16-bit words and back, finds the A1 mark with its missing clock, and computes
// the CRC. Everything else is the program's, which has 64 us for each word.
//
// Written from the description of the chip in github.com/1801BM1/k1801 (folder 128, CC-BY 3.0) and from facts in MAME's
// device (src/devices/machine/1801vp128.cpp, BSD-3-Clause, Sergey Svishchev).
class K1801Vp128 {
public:
  static constexpr std::size_t kMostDrives = 4;

  // What a board makes of the two select bits.
  enum class Wiring : std::uint8_t {
    Lines,   // the BK's: each bit is a drive's select line, so there are two drives
    Decoded, // the UKNC's: a number from 0 to 3, inverted, that counts only while bit 10 is set
  };

  // 177130, written.
  static constexpr std::uint16_t kDriveSelect = 0x0003;
  static constexpr std::uint16_t kMotor = 0x0010;
  static constexpr std::uint16_t kSide = 0x0020;
  static constexpr std::uint16_t kInward = 0x0040;      // the step's direction: to higher cylinders
  static constexpr std::uint16_t kStep = 0x0080;        // a pulse, not a level
  static constexpr std::uint16_t kFindMark = 0x0100;    // set and then cleared: look for the next mark
  static constexpr std::uint16_t kWriteMark = 0x0200;   // leave out the mark's clock pulse
  static constexpr std::uint16_t kSelectDrive = 0x0400; // with Wiring::Decoded; precompensation on the BK
  // and read.
  static constexpr std::uint16_t kTrack0 = 0x0001;
  static constexpr std::uint16_t kReady = 0x0002;
  static constexpr std::uint16_t kWriteProtected = 0x0004;
  static constexpr std::uint16_t kTransfer = 0x0080; // a word is ready, or wanted
  static constexpr std::uint16_t kCrc = 0x4000; // reading: the CRC came out right; writing: it is going onto the disk
  static constexpr std::uint16_t kIndex = 0x8000;

  // `now` below counts the clocks of `clock_hz`.
  void connect(std::span<FloppyDrive* const> drives, std::int64_t clock_hz, Wiring wiring = Wiring::Lines);

  void bus_reset(std::int64_t now);
  void catch_up(std::int64_t now);

  [[nodiscard]] std::uint16_t read_status(std::int64_t now);
  void write_control(std::uint16_t value, std::int64_t now);
  [[nodiscard]] std::uint16_t read_data(std::int64_t now);
  void write_data(std::uint16_t value, std::int64_t now);

  [[nodiscard]] bool motor_on() const { return (control_ & kMotor) != 0; }
  [[nodiscard]] bool writing() const { return mode_ == Mode::Write; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Mode : std::uint8_t { Held, Search, Read, Write };

  static constexpr int kNoDrive = -1;

  [[nodiscard]] FloppyDrive* selected() const {
    return drive_ == kNoDrive ? nullptr : drives_[static_cast<std::size_t>(drive_)];
  }
  [[nodiscard]] int drive_for(std::uint16_t control) const;
  [[nodiscard]] int side() const { return (control_ & kSide) != 0 ? 1 : 0; }
  [[nodiscard]] int cells_on_track() const;
  void find_head();
  void advance(int clocks);
  void read_cell(bool cell);
  void read_word();
  [[nodiscard]] bool next_written_cell();
  void load_byte();
  void encode(std::uint8_t value);
  void update_crc(bool bit);
  void begin_write();
  void end_write();

  std::array<FloppyDrive*, kMostDrives> drives_{}; // those there are, first
  std::size_t drive_count_ = 0;
  Wiring wiring_ = Wiring::Lines;
  int drive_ = kNoDrive; // the one selected
  std::int64_t caught_up_ = 0;
  std::uint16_t control_ = 0;
  Mode mode_ = Mode::Search;
  bool transfer_ = false;
  bool crc_flag_ = false;
  std::uint16_t read_buffer_ = 0;
  std::uint16_t write_buffer_ = 0;

  int cell_ = 0;                 // the next cell to pass the head
  int cells_ = 0;                // on the track that number is for
  std::uint16_t cells_seen_ = 0; // the last sixteen, or those still to be written
  std::uint16_t data_ = 0;
  std::uint16_t crc_ = 0;
  int cells_left_ = 0;       // of the word read, or of the byte written
  bool data_cell_ = false;   // the next one carries data, not the clock
  bool high_byte_ = false;   // is the next to be written
  bool crc_running_ = false; // since the first mark written
  bool last_bit_ = false;

  std::vector<std::uint8_t> written_cells_; // the track being written, as MfmTrack packs it
  WeakBitRng weak_;
};

} // namespace vitrine::devices

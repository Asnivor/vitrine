// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// DEC's RX11 with its RX01, two 8-inch drives of 77 tracks and 26 sectors of 128 bytes, and the Soviet controllers
// that behave as it does: RT-11's DX. The controller has a buffer of one sector. A program fills or empties it a byte
// at a time, and has it written to the disk or read from it by giving a sector and a track.
//
// Written from the registers as DEC's RX01 documents describe them, and from what the MC1201.01's ROM and RT-11's
// DX.SYS do with them.
class Rx01 {
public:
  static constexpr std::size_t kDrives = 2;

  // The control register.
  static constexpr std::uint16_t kGo = 0000001;
  static constexpr std::uint16_t kUnit = 0000020;
  static constexpr std::uint16_t kDone = 0000040;
  static constexpr std::uint16_t kEnable = 0000100; // the interrupt
  static constexpr std::uint16_t kTransfer = 0000200; // the data register is waited for
  static constexpr std::uint16_t kInitialise = 0040000;
  static constexpr std::uint16_t kError = 0100000;
  // The status, in the data register when a command is done.
  static constexpr std::uint8_t kCheckError = 0001;
  static constexpr std::uint8_t kInitialised = 0004;
  static constexpr std::uint8_t kDeleted = 0100;
  static constexpr std::uint8_t kReady = 0200; // after the command that asks for it
  // Some of the error codes that the last command gives.
  static constexpr std::uint8_t kNoSuchTrack = 0040;
  static constexpr std::uint8_t kNoSector = 0070;
  static constexpr std::uint8_t kNoSignal = 0110; // from the head: no disk
  static constexpr std::uint8_t kBadData = 0200;

  void connect(std::span<FloppyDrive* const> drives, std::int64_t clock_hz);
  void reset();
  void clock(int cycles);

  [[nodiscard]] std::uint16_t read_control() const { return control_; }
  std::uint8_t read_data();
  void write_control(std::uint16_t value);
  void write_data(std::uint8_t value);

  // The interrupt request, until it is taken.
  [[nodiscard]] bool interrupt() const { return interrupt_; }
  void take_interrupt() { interrupt_ = false; }
  [[nodiscard]] bool busy() const { return state_ != State::Idle; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class State : std::uint8_t { Idle, Fill, Empty, SectorNumber, TrackNumber, Seek, Search, Sector, Status };
  enum Command : std::uint8_t {
    kFillBuffer = 0,
    kEmptyBuffer = 1,
    kWriteSector = 2,
    kReadSector = 3,
    kNothing = 4,
    kReadStatus = 5,
    kWriteDeleted = 6,
    kReadError = 7,
  };
  static constexpr std::size_t kSectorBytes = 128;

  [[nodiscard]] FloppyDrive& drive() { return *drives_[unit_]; }
  [[nodiscard]] int microseconds(std::int64_t count) const {
    return static_cast<int>(clock_hz_ * count / 1'000'000);
  }
  void begin();
  void request();
  void next_step();
  void seek();
  void find_sector();
  void read_sector();
  void write_sector();
  void fail(std::uint8_t code);
  void finish();

  std::array<FloppyDrive*, kDrives> drives_{};
  std::int64_t clock_hz_ = 1;

  std::uint16_t control_ = kDone;
  State state_ = State::Idle;
  std::uint8_t command_ = 0;
  std::uint8_t unit_ = 0;
  bool interrupt_ = false;
  std::uint8_t data_ = 0;
  std::uint8_t status_ = 0;
  std::uint8_t error_ = 0;
  std::uint8_t sector_ = 0;
  std::uint8_t track_ = 0;
  std::uint8_t position_ = 0; // in the buffer
  std::array<std::uint8_t, kSectorBytes> buffer_{};
  int wait_ = 0; // clocks to the next step
  WeakBitRng weak_;
};

} // namespace vitrine::devices

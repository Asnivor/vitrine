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

// The computer's side of the controller: its memory. False when nothing replied at the address.
class KmdHost {
public:
  virtual ~KmdHost() = default;
  virtual bool kmd_read(std::uint32_t address, std::uint16_t& value) = 0;
  virtual bool kmd_write(std::uint32_t address, std::uint16_t value) = 0;
};

// The КМД, the floppy controller of the later DVKs, whose disks RT-11 calls MY. A program writes a command, waits for the
// request for data and writes the address of four words that say the rest; the controller then does all of it by itself
// and moves the data straight to and from memory.
//
// Written from descriptions of the registers in simh-dvk's pdp11_kmd.c (Serge Vakulenko, GPL-2.0-or-later) and dvk-fpga
// (AGPL-3.0, read for facts), and from what the MC1201.02's ROM and RT-11's MY.SYS do with them.
class Kmd {
public:
  static constexpr std::size_t kDrives = 4;

  // The control register.
  static constexpr std::uint16_t kGo = 0000001;
  static constexpr std::uint16_t kDone = 0000040;
  static constexpr std::uint16_t kEnable = 0000100; // the interrupt
  static constexpr std::uint16_t kTransfer = 0000200; // the data register is waited for
  static constexpr std::uint16_t kExtension = 0037400; // of the block's address, to 22 bits
  static constexpr std::uint16_t kReset = 0040000;
  static constexpr std::uint16_t kError = 0100000;
  // The data register, read after a command.
  static constexpr std::uint16_t kDataError = 0000001; // or a write-protected disk
  static constexpr std::uint16_t kReady = 0000004;
  static constexpr std::uint16_t kCylinderError = 0000020;
  static constexpr std::uint16_t kNoSector = 0000040;
  static constexpr std::uint16_t kMarked = 0000100;
  static constexpr std::uint16_t kNoIndex = 0000200;
  static constexpr std::uint16_t kNoMemory = 0004000;

  explicit Kmd(KmdHost& host) : host_(host) {}

  void connect(std::span<FloppyDrive* const> drives, std::int64_t clock_hz);
  void reset();
  void clock(int cycles);

  [[nodiscard]] std::uint16_t read_control() const { return control_; }
  [[nodiscard]] std::uint16_t read_data() const;
  void write_control(std::uint16_t value);
  void write_data(std::uint16_t value);

  // The interrupt request, until it is taken.
  [[nodiscard]] bool interrupt() const { return interrupt_; }
  void take_interrupt() { interrupt_ = false; }
  [[nodiscard]] bool busy() const { return state_ != State::Idle; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class State : std::uint8_t { Idle, Address, Seek, Search, Sector };
  enum Command : std::uint8_t {
    kRead = 0,
    kWrite = 1,
    kReadMarked = 2,
    kWriteMarked = 3,
    kReadTrack = 4,
    kReadId = 5,
    kFormat = 6,
    kSeek = 7,
    kSetParameters = 8,
    kReadErrors = 9,
    kLoad = 15,
  };

  [[nodiscard]] FloppyDrive& drive() { return *drives_[static_cast<std::size_t>(unit_)]; }
  [[nodiscard]] int milliseconds(int count) const { return static_cast<int>(clock_hz_ / 1000 * count); }
  [[nodiscard]] bool writes() const {
    return command_ == kWrite || command_ == kWriteMarked || command_ == kFormat;
  }
  bool read_block();
  void begin();
  void next_step();
  void find_sector();
  void move_sector();
  bool read_sector(const FluxDisk::Track& track);
  bool write_sector(const FluxDisk::Track& track);
  void format_track();
  void next_sector();
  void fail(std::uint16_t error);
  void finish();

  KmdHost& host_;
  std::array<FloppyDrive*, kDrives> drives_{};
  std::int64_t clock_hz_ = 1;

  std::uint16_t control_ = kDone;
  std::uint16_t errors_ = 0;
  State state_ = State::Idle;
  std::uint8_t command_ = 0;
  bool interrupt_ = false;
  std::uint32_t block_ = 0; // the four words' address
  int unit_ = 0;
  int head_ = 0;
  int cylinder_ = 0;
  int sector_ = 1;
  std::uint32_t address_ = 0;
  std::uint32_t words_ = 0;
  int wait_ = 0;       // clocks to the next step
  int motor_time_ = 0; // clocks until the motors stop
  WeakBitRng weak_;
};

} // namespace vitrine::devices

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: SIMH @ 990b388103
//               AltairZ80/s100_mdsad.c (MIT licence, Copyright (c) 2007-2022 Howard M. Harte), for the registers,
// the orders and commands, the checksum and the image's order of sides
// Modifications: written anew as a device of Vitrine's; the sectors pass in time and not by counting questions

#pragma once

#include "devices/storage/floppy/media/hard_sector_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::devices {

// North Star's MDS-A-D disk controller, of the Horizon: 5.25-inch disks of 35 tracks with ten hard sectors, of 256
// bytes in single density and 512 in double, on one side or two. See README.md.
//
// It sits in a kilobyte of memory and is only ever read: the PROM in the first quarter, and in the others the byte to
// write, the drive's orders and a command are the low eight bits of the address that is read.
class NorthStarMdsad {
public:
  static constexpr std::size_t kDrives = 4;
  static constexpr int kTracks = 35;
  static constexpr int kSectors = 10;
  static constexpr int kSingleBytes = 256;
  static constexpr int kDoubleBytes = 512;

  struct Drive {
    std::shared_ptr<HardSectorDisk> disk;
    int cylinder = 0;
    std::uint64_t steps = 0; // tracks the head has moved, for its sound
  };

  // `clock_hz` is the clock that the times are given in. `single` makes it the older MDS-A, of single density alone,
  // whose PROM takes two quarters and whose one register of commands is laid out differently.
  explicit NorthStarMdsad(std::int64_t clock_hz, bool single = false) : clock_hz_(clock_hz), single_(single) {}

  void reset();
  // A read of the controller's second, third or fourth quarter: `address` is from its start (0x100 to 0x3FF).
  std::uint8_t read(int address, std::int64_t now);

  [[nodiscard]] Drive& drive(std::size_t index) { return drives_[index]; }
  [[nodiscard]] const Drive& drive(std::size_t index) const { return drives_[index]; }
  [[nodiscard]] bool motors_on(std::int64_t now) const { return now < motors_until_; }

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] Drive* chosen() { return selected_ < 0 ? nullptr : &drives_[static_cast<std::size_t>(selected_)]; }
  [[nodiscard]] std::int64_t sector_clocks() const { return clock_hz_ / 50; } // 300 turns a minute, ten sectors
  // The holes that have passed since the start of time, with a disk turning.
  [[nodiscard]] std::int64_t holes(std::int64_t now) const { return now / sector_clocks(); }
  void write_orders(int value);
  std::uint8_t read_single(int address, std::int64_t now);
  void begin_write(std::int64_t now);
  // A disk in the chosen drive that this controller can read, turning.
  [[nodiscard]] bool turning(std::int64_t now) const;
  void command(int value, std::int64_t now);
  std::uint8_t read_data(std::int64_t now);
  void write_data(std::uint8_t value, std::int64_t now);

  std::int64_t clock_hz_;
  bool single_;
  std::array<Drive, kDrives> drives_;
  int selected_ = 0;
  bool double_density_ = false; // of what is written
  int side_ = 0;
  bool step_in_ = false;
  bool step_ = false;
  std::int64_t motors_until_ = 0;
  std::int64_t flag_cleared_ = 0; // the hole count when the sector flag was last put out
  bool interrupts_ = false;

  // the sector being read
  int read_count_ = -1; // -1: none begun
  int read_cylinder_ = 0;
  int read_side_ = 0;
  int read_sector_ = 0;
  std::uint8_t checksum_ = 0;
  // the sector being written
  bool writing_ = false;
  std::int64_t write_hole_ = 0;
  int sync_left_ = 0;
  int write_count_ = 0;
};

// An .nsi image: the sectors in order, a second side after the first with its tracks from the innermost outwards. Its
// size says which of the three kinds of disk it is.
[[nodiscard]] HardSectorDisk read_nsi(std::span<const std::uint8_t> image);
// Whether an image, or its first 3K, has a system for the Advantage: that machine's PROM only starts a fifth sector
// that begins with a page in its RAM and has a jump in its eleventh byte.
[[nodiscard]] bool starts_advantage(std::span<const std::uint8_t> image);
[[nodiscard]] std::vector<std::uint8_t> write_nsi(const HardSectorDisk& disk);

} // namespace vitrine::devices

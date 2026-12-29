// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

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

// PolyMorphic Systems' disk controller for the Poly-8813's own 5.25-inch drives: one side of 35 tracks with ten hard
// sectors of 256 bytes, in FM. See README.md.
//
// Its parts are an 8255 for the drives and an MC6852, a synchronous serial chip, for the bytes:
//   8255 port A  the drive, 1 to 3
//        port B  strobed at every sector's hole: the sector (bits 0-3), track 0 (bit 4), write-protected (bit 5)
//        port C  the strobe's interrupt (bit 0), the motors (3), write (4), read (5), step inwards (6), step (7)
//   6852         a control register that says which register the data port writes, and the bytes
class PolyMiniDisk {
public:
  static constexpr std::size_t kDrives = 3;
  static constexpr int kTracks = 35;
  static constexpr int kSectors = 10;
  static constexpr int kDataBytes = 256;
  static constexpr int kRawBytes = 312; // that pass between two holes: 20 ms at 125,000 bits a second

  struct Drive {
    std::shared_ptr<HardSectorDisk> disk;
    int cylinder = 0;
    std::uint64_t steps = 0; // tracks the head has moved, for its sound
  };

  // `clock_hz` is the clock that the times are given in.
  explicit PolyMiniDisk(std::int64_t clock_hz) : clock_hz_(clock_hz) {}

  void reset(std::int64_t now);

  // The serial chip's two ports.
  [[nodiscard]] std::uint8_t read_serial(bool data, std::int64_t now);
  void write_serial(bool data, std::uint8_t value, std::int64_t now);
  // The 8255's four.
  [[nodiscard]] std::uint8_t read_port(int port);
  void write_port(int port, std::uint8_t value);

  // When the next sector's hole passes, whether a disk turns or not; pass_hole() is for when it has.
  [[nodiscard]] std::int64_t next_hole() const { return next_hole_; }
  void pass_hole();
  // The interrupt that a hole asks for, until port B is read.
  [[nodiscard]] bool interrupt() const { return strobed_ && (port_c_ & kInterruptOn) != 0; }

  [[nodiscard]] Drive& drive(std::size_t index) { return drives_[index]; }
  [[nodiscard]] const Drive& drive(std::size_t index) const { return drives_[index]; }
  [[nodiscard]] bool motors_on() const { return (port_c_ & kMotors) != 0; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint8_t kInterruptOn = 0x04, kMotors = 0x08;

  [[nodiscard]] Drive* chosen();
  [[nodiscard]] Drive* turning(); // the chosen drive, with a disk in it and the motors on
  // The byte that passes under the head, counted from the sector's hole.
  [[nodiscard]] int byte_at(std::int64_t now) const;
  void find_sync(int passed);
  void set_port_c(std::uint8_t value);

  std::int64_t clock_hz_;
  std::array<Drive, kDrives> drives_;

  // the 8255
  std::uint8_t port_a_ = 0;
  std::uint8_t port_b_ = 0;
  std::uint8_t port_c_ = 0;
  bool strobed_ = false; // port B holds what the program hasn't read

  std::int64_t last_hole_ = 0;
  std::int64_t next_hole_ = 0;
  int sector_ = 0;

  // the 6852
  std::uint8_t control_ = 0x03; // its receiver and transmitter held in reset
  std::uint8_t control2_ = 0;
  std::uint8_t sync_ = 0;
  // Reading and writing begin at the hole after they are asked for, and last until the next one.
  bool reading_ = false;
  bool writing_ = false;
  int write_at_ = 0;    // the place of the next byte from the program
  int searched_ = 0;    // bytes looked at for the sync bytes
  int read_at_ = -1;    // the place of the next byte for the program; -1 until the sync bytes have passed
};

// A .pm image, as Bob Bybee's emulator keeps one: the sectors' 256 bytes in order. It may stop after the last sector
// in use.
[[nodiscard]] HardSectorDisk read_pm(std::span<const std::uint8_t> image);
[[nodiscard]] std::vector<std::uint8_t> write_pm(const HardSectorDisk& disk);
// Whether an image begins with a directory of PolyMorphic's system. `bytes` is the start of it, `size` all its length.
[[nodiscard]] bool looks_like_pm(std::span<const std::uint8_t> bytes, std::uint64_t size);

} // namespace vitrine::devices

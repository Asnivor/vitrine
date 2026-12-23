// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/controllers/upd765/upd765.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::pc6001 {

// The PC-6601's and PC-6601SR's 3.5-inch drives: a uPD765 in its DMA mode whose bytes go to and from a buffer of four
// 256-byte pages on the board, so the Z80 never waits for a byte. Written from the disk code in the machines' ROMs
// (voicerom.66 3800 to 3C01, systemrom2.68 7000 to 751C) and PC6001V's names for the ports:
//
//   D0 to D3   the buffer's pages; the byte is addressed by the upper half of the port (OUT (C), with B)
//   D4         the motors as they are (bits 0 and 1, low for on)
//   D6         the motors
//   D8         write precompensation (bit 0 low from track 21, or 60 on the SR's 80-track disks)
//   DA         how many pages a transfer has: 0F minus this
//   DC, DD     the uPD765's status and data
//   DE         the data separator's window (the ROM tries other values when a sector doesn't read)
//   B1 bit 2   low for these drives, high for an external unit at the same ports
//   B2 bit 0   the uPD765's interrupt, while bit 0 of B3 is low
//
// The ROM's drives are number 0 and 1. The PC-6601 formats 40 tracks of one side (163,840 bytes), the SR 80.
class InternalDisk {
public:
  using Drive = devices::FloppyDrive;

  void configure(int clock, bool eighty_tracks, bool second_drive);
  void reset();
  void clock();

  // False for a port that isn't the interface's.
  [[nodiscard]] static bool owns(int port) { return port >= 0xD0 && port <= 0xDF; }
  std::uint8_t read(std::uint16_t port);
  void write(std::uint16_t port, std::uint8_t value);
  [[nodiscard]] bool interrupt() const { return fdc_.int_pending(); }
  [[nodiscard]] bool active() const { return fdc_.active(); }

  [[nodiscard]] Drive& drive(std::size_t index) { return drives_[index]; }
  [[nodiscard]] const Drive& drive(std::size_t index) const { return drives_[index]; }

  // A disk image of any kind: D88, or its sectors alone (one side of 40 or 80 tracks of sixteen 256-byte sectors).
  [[nodiscard]] static devices::FluxDisk decode(std::span<const std::uint8_t> image, bool eighty_tracks);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kPage = 256;
  static constexpr int kPages = 4;
  static constexpr int kDivider = 8; // the controller runs in steps of so many T-states

  void transfer();

  devices::Upd765 fdc_;
  std::array<Drive, 2> drives_;
  std::array<std::uint8_t, kPage * kPages> buffer_{};
  int length_ = 0;   // the transfer's bytes
  int position_ = 0; // and how many have gone
  int elapsed_ = 0;
  std::uint8_t motors_ = 0xFF;
};
} // namespace vitrine::cores::pc6001

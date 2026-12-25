// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/hard_sector_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace vitrine::devices {

// MITS' 88-DCDD, the Altair 8800's disk controller, with its Pertec 8-inch drives: 77 tracks of 32 hard sectors, each
// of 137 bytes after its hole. It has no memory: the computer reads and writes every byte as it passes the head, one in
// 32 microseconds. The status register's bits are low when what they say is true.
//
// Time is given in clocks of 2 MHz, the Altair's.
class MitsDcdd {
public:
  static constexpr int kClockHz = 2'000'000;
  static constexpr std::size_t kDrives = 4; // of the sixteen it can choose between
  static constexpr int kTracks = 77;
  static constexpr int kSectors = 32;
  static constexpr int kSectorBytes = 137;
  static constexpr HardSectorDisk::Layout kLayout{kTracks, 1, kSectors, kSectorBytes};

  static constexpr int kSectorClocks = kClockHz * 60 / 360 / kSectors; // 360 turns a minute
  static constexpr int kByteClocks = kClockHz / 1'000'000 * 32;

  // Status bits.
  static constexpr int kWriteDataWanted = 0x01;
  static constexpr int kHeadMayMove = 0x02;
  static constexpr int kHeadLoaded = 0x04;
  static constexpr int kInterruptsOn = 0x20;
  static constexpr int kTrackZero = 0x40;
  static constexpr int kReadDataReady = 0x80;
  // Control bits.
  static constexpr int kStepIn = 0x01;
  static constexpr int kStepOut = 0x02;
  static constexpr int kLoadHead = 0x04;
  static constexpr int kUnloadHead = 0x08;
  static constexpr int kEnableInterrupts = 0x10;
  static constexpr int kDisableInterrupts = 0x20;
  static constexpr int kWriteEnable = 0x80;
  // With the drive's number: leave it.
  static constexpr int kDeselect = 0x80;

  struct Drive {
    std::shared_ptr<HardSectorDisk> disk;
    int cylinder = 0;
    std::uint64_t steps = 0; // tracks the head has moved, for its sound
  };

  void reset();

  // The three ports, &08 to &0A on the Altair.
  [[nodiscard]] std::uint8_t read_status(std::int64_t now) const;
  void select(std::uint8_t value);
  [[nodiscard]] std::uint8_t read_sector(std::int64_t now) const;
  void write_control(std::uint8_t value, std::int64_t now);
  std::uint8_t read_data(std::int64_t now);
  void write_data(std::uint8_t value, std::int64_t now);

  [[nodiscard]] int selected() const { return selected_; } // -1 for none
  [[nodiscard]] bool head_loaded() const { return head_loaded_; }
  [[nodiscard]] Drive& drive(std::size_t index) { return drives_[index]; }
  [[nodiscard]] const Drive& drive(std::size_t index) const { return drives_[index]; }

  void sync_state(emu::StateArchive& archive);

private:
  // The drive chosen, if there is a disk in it.
  [[nodiscard]] const Drive* chosen() const;
  [[nodiscard]] bool head_ready(std::int64_t now) const { return head_loaded_ && now >= head_settled_; }
  // The last byte to have passed since the hole, or -1.
  [[nodiscard]] static int byte_under_head(std::int64_t now);
  [[nodiscard]] bool writing(std::int64_t now) const { return write_sector_ == now / kSectorClocks; }
  [[nodiscard]] bool wants_byte(std::int64_t now) const;

  std::array<Drive, kDrives> drives_;
  int selected_ = -1;
  bool head_loaded_ = false;
  bool interrupts_ = false;
  std::int64_t head_settled_ = 0;
  std::int64_t step_end_ = 0;
  // Holes are counted from the start of time. The byte last read:
  std::int64_t read_sector_ = -1;
  int read_byte_ = -1;
  // What is being written:
  std::int64_t write_sector_ = -1;
  std::int64_t write_start_ = 0;
  int write_byte_ = 0;
};

} // namespace vitrine::devices

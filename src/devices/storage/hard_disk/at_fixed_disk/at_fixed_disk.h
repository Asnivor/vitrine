// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/hard_disk/disk_image.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// The hard disk interface of the PC AT, at 1F0h to 1F7h and 3F6h with interrupt 14: IBM's adapter (a Western Digital
// WD1003 with its drives), or two IDE drives, which behave as it does and have commands of their own besides. The
// processor moves the data itself, 16 bits at a time. Written from the WD1003-WA2's manual, IBM's Technical Reference
// and the ATA standard (X3.221).
//
// Times are the machine's, in microseconds. A drive turns at 3600 rpm and takes the seeks of a small drive of 1990.
class AtFixedDisk {
public:
  enum class Kind : std::uint8_t { kWd1003, kIde };
  static constexpr std::size_t kDrives = 2;
  static constexpr std::int64_t kNever = INT64_MAX;

  explicit AtFixedDisk(Kind kind) : kind_(kind) { reset(); }

  void attach(std::size_t drive, DiskImage* disk);
  // The same disk after a state was loaded, with the shape that the system had given it.
  void reattach(std::size_t drive, DiskImage* disk) { drives_[drive].disk = disk; }
  void reset();

  // Ports 1F1h to 1F7h by their low three bits, and the data register.
  std::uint8_t read(int reg, std::int64_t time);
  void write(int reg, std::uint8_t value, std::int64_t time);
  std::uint16_t read_data(std::int64_t time);
  void write_data(std::uint16_t value, std::int64_t time);
  // 3F6h.
  [[nodiscard]] std::uint8_t alternate_status() const { return status(); }
  void write_control(std::uint8_t value);

  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return event_; }
  [[nodiscard]] bool interrupt() const { return interrupt_ && (control_ & 0x02) == 0; }

  // For the machine's light and noises.
  [[nodiscard]] bool busy() const { return phase_ != Phase::kIdle; }
  [[nodiscard]] std::uint64_t steps_taken() const { return steps_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Phase : std::uint8_t { kIdle, kCommand, kReading, kWriting, kStoring };
  struct Drive {
    DiskImage* disk = nullptr;
    int heads = 0; // as the system has set them
    int sectors = 0;
    int cylinder = 0;
    int multiple = 0;
  };
  static constexpr std::size_t kMostMultiple = 16;

  [[nodiscard]] Drive& drive() { return drives_[selected()]; }
  [[nodiscard]] const Drive& drive() const { return drives_[selected()]; }
  [[nodiscard]] std::size_t selected() const { return head_ >> 4 & 1; }
  [[nodiscard]] std::uint8_t status() const;
  void start(std::uint8_t command, std::int64_t time);
  void finish(std::uint8_t error = 0);
  void end_command();
  [[nodiscard]] bool locate(std::uint64_t& sector) const;
  void next_sector();
  [[nodiscard]] std::int64_t seek_time(int cylinder);
  [[nodiscard]] std::int64_t sector_time() const;
  void load_block(std::int64_t time);
  void store_block(std::int64_t time);
  void identify();
  [[nodiscard]] int block_sectors() const;

  Kind kind_;
  std::array<Drive, kDrives> drives_{};
  std::uint8_t error_ = 1;
  std::uint8_t features_ = 0;
  std::uint8_t count_ = 1;
  std::uint8_t sector_ = 1;
  std::uint8_t cylinder_low_ = 0, cylinder_high_ = 0;
  std::uint8_t head_ = 0; // and which drive
  std::uint8_t control_ = 0;
  std::uint8_t command_ = 0;
  Phase phase_ = Phase::kIdle;
  bool data_request_ = false;
  bool failed_ = false;
  bool interrupt_ = false;
  int left_ = 0; // sectors of the command still to come
  std::array<std::uint8_t, DiskImage::kSectorBytes * kMostMultiple> buffer_{};
  std::uint32_t position_ = 0, filled_ = 0;
  std::int64_t event_ = kNever;
  std::int64_t media_time_ = 0; // when the drive has the next sector under its head
  std::uint64_t steps_ = 0;
};

} // namespace vitrine::devices

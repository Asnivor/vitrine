// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/hard_disk/disk_image.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// Western Digital's WD1002-HD0: a board between a Z80's bus and an ST-506 hard disk (the Kaypro 10's). Eight ports: a
// buffer of one sector that the CPU fills or empties at its own speed, and the "task file" of the WD1010 on it:
//
//   0 the buffer   1 error (written: write precompensation)   2 sector count   3 sector   4, 5 cylinder
//   6 SDH: bits 0-2 head, 3-4 drive, 5-6 sector size, 7 ECC   7 status (written: command)
//
// One drive is connected, and answers to whichever drive number is selected. Sectors are of 512 bytes. Times are the
// machine's, in microseconds. README.md has the sources.
class Wd1002 {
public:
  static constexpr std::int64_t kNever = INT64_MAX;
  static constexpr int kPorts = 8;

  // `first_sector`: the lowest number that the machine's formatter gives a sector.
  explicit Wd1002(int first_sector);

  // A WD1010 on a board that leaves the buffer to the program (DEC's for the Rainbow): it says itself when it has
  // filled or emptied it (`buffer_ready`), and the board interrupts it for that and at a command's end. Set at
  // construction.
  void set_buffer_by_hand(bool by_hand) { by_hand_ = by_hand; }
  void buffer_ready(std::int64_t time);
  // Until the status is read.
  [[nodiscard]] bool interrupt() const { return interrupt_; }

  void attach(DiskImage* disk); // null: no drive
  // How the machine's formatter divides the disk, where the image doesn't tell. After `attach` and `reattach`.
  void set_shape(const DiskShape& shape) { shape_ = shape; }
  // The same disk after a state was loaded.
  void reattach(DiskImage* disk);
  void reset();

  std::uint8_t read(int port, std::int64_t time);
  void write(int port, std::uint8_t value, std::int64_t time);
  [[nodiscard]] std::uint8_t peek(int port) const;

  void run_to(std::int64_t time);
  [[nodiscard]] bool busy() const { return phase_ != Phase::kIdle; }
  [[nodiscard]] std::uint64_t steps_taken() const { return steps_; }
  [[nodiscard]] int current_cylinder() const { return at_cylinder_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Phase : std::uint8_t {
    kIdle,
    kFilling, // the CPU has the buffer to fill
    kWorking, // the drive moves, or a sector passes its head
  };

  [[nodiscard]] std::uint8_t status() const;
  void start(std::uint8_t command, std::int64_t time);
  void work();
  void finish_sector();
  void finish(std::uint8_t error);
  void format_track();
  void begin_writing(std::int64_t time);
  [[nodiscard]] int cylinder() const { return (cylinder_high_ << 8 | cylinder_low_) & 0x3FF; }
  [[nodiscard]] int head() const { return size_drive_head_ & 0x07; }
  [[nodiscard]] bool locate(std::uint64_t& sector) const;
  [[nodiscard]] std::int64_t sector_time() const;
  [[nodiscard]] std::int64_t seek_time(int target);

  DiskShape shape_{306, 4, 17};
  int first_sector_;
  DiskImage* disk_ = nullptr;

  std::array<std::uint8_t, DiskImage::kSectorBytes> buffer_{};
  std::uint32_t position_ = 0;
  std::uint8_t error_ = 0;
  std::uint8_t precompensation_ = 0;
  std::uint8_t count_ = 0;
  std::uint8_t sector_ = 0;
  std::uint8_t cylinder_low_ = 0;
  std::uint8_t cylinder_high_ = 0;
  std::uint8_t size_drive_head_ = 0;
  std::uint8_t command_ = 0;
  Phase phase_ = Phase::kIdle;
  bool data_request_ = false;
  bool failed_ = false;
  bool by_hand_ = false;
  bool interrupt_ = false;
  bool ending_ = false; // by hand: a read whose buffer was emptied
  int at_cylinder_ = 0;
  std::int64_t event_ = kNever;
  std::uint64_t steps_ = 0;
};

} // namespace vitrine::devices

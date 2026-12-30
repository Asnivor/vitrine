// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/hard_sector_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace vitrine::cores::advantage {

// The Advantage's disk controller and its two drives, with disks of 35 tracks and ten hard sectors of 512 bytes. The
// program finds the sector and counts its bytes; the hardware makes the processor wait for each. The times are in the
// processor's clocks, of 4 MHz. From the Technical Manual (00464B), sections 3.7 and 4.1.5.
class DiskController {
public:
  static constexpr std::size_t kDrives = 2;
  static constexpr int kTracks = 35;
  static constexpr int kSectors = 10;
  static constexpr int kSectorBytes = 512;

  struct Drive {
    std::shared_ptr<devices::HardSectorDisk> disk;
    int cylinder = 0;
    std::uint64_t steps = 0; // for its sound
  };
  // A byte, and when it has come or gone: the processor waits until then.
  struct Transfer {
    std::uint8_t value = 0xFF;
    std::int64_t until = 0;
  };

  void reset();
  void set_motors(bool on);
  [[nodiscard]] bool motors() const { return motors_; }
  [[nodiscard]] Drive& drive(std::size_t index) { return drives_[index]; }
  [[nodiscard]] const Drive& drive(std::size_t index) const { return drives_[index]; }
  [[nodiscard]] int selected() const { return selected_; }

  void write_control(std::uint8_t value);
  // The four bits of the status register: protected, track 0, the sector mark and the data as they pass.
  [[nodiscard]] std::uint8_t status(std::int64_t now) const;
  // The sector under the heads, or the last one for 50 microseconds after its end. 15 after the index hole.
  [[nodiscard]] int sector(std::int64_t now) const;

  void begin_read(std::int64_t now);
  void end_read() { reading_ = false; }
  void begin_write(std::int64_t now);
  [[nodiscard]] Transfer read_sync(std::int64_t now);
  [[nodiscard]] Transfer read(std::int64_t now);
  [[nodiscard]] std::int64_t write(std::uint8_t value, std::int64_t now);

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] devices::HardSectorDisk* turning() const;
  void take_place(std::int64_t now);

  std::array<Drive, kDrives> drives_;
  bool motors_ = false;
  int selected_ = -1;
  int side_ = 0;
  bool step_ = false;

  bool reading_ = false;
  bool writing_ = false;
  // the sector being read or written, and the byte
  std::int64_t start_ = 0; // when its hole passed
  int cylinder_ = 0;
  int head_ = 0;
  int number_ = 0;
  int count_ = 0; // of bytes read after the sync byte, or written at all
  bool synced_ = false;
  int written_ = 0; // after the sync byte
  std::uint8_t checksum_ = 0;
};

} // namespace vitrine::cores::advantage

// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Dirk Best
// Derived from: MAME @ db241df3f0 src/devices/bus/apricot/expansion/winchester.cpp (the board's ports and buffer)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/hard_disk/disk_image.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace vitrine::cores::apricot {

// The Apricot Xi's hard disk board: Western Digital's WD1010 with 8K of memory between it and the processor, which
// moves up to 16 sectors at a time through one port. Its ports, all even:
//
//   0E0  the WD1010's eight registers
//   1E0  read: its interrupt; written: eight lines, one for each address (heads, drives, the buffer)
//   1F0  the buffer
//
// A track has 16 sectors of 512 bytes, numbered from 0.
class Winchester {
public:
  // `disk`: null for none. A state's own disk goes in with `reattach`, which leaves the drive where it was.
  void attach(devices::DiskImage* disk);
  void reattach(devices::DiskImage* disk);
  void reset();

  [[nodiscard]] static bool decodes(int port) {
    return (port >= 0xE0 && port < 0xF0) || (port >= 0x1E0 && port <= 0x1F0);
  }
  [[nodiscard]] std::uint8_t read(int port);
  void write(int port, std::uint8_t value);

  // Times are the processor's clocks.
  void run_to(std::int64_t now);
  [[nodiscard]] bool interrupt() const { return interrupt_; }
  [[nodiscard]] bool busy() const { return stage_ != Stage::kIdle; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();
  static constexpr std::size_t kBufferBytes = 0x2000;

  enum class Stage : std::uint8_t {
    kIdle,
    kMoving,   // the heads
    kSector,   // one is under them
    kWaiting,  // for the processor to have filled the buffer
  };

  void set_line(int line, bool high);
  void command(std::uint8_t value);
  void do_sector();
  void next_sector();
  void finish(std::uint8_t error);
  [[nodiscard]] std::uint8_t status() const;
  [[nodiscard]] bool selected() const { return disk_ != nullptr && drive_ == 1; }
  [[nodiscard]] int cylinder() const { return (registers_[5] & 7) << 8 | registers_[4]; }
  [[nodiscard]] bool locate(int sector, std::uint64_t& position) const;
  void measure();

  devices::DiskImage* disk_ = nullptr;
  int heads_ = 4;
  int cylinders_ = 0;

  std::array<std::uint8_t, kBufferBytes> buffer_{};
  std::uint16_t position_ = 0;
  bool processor_has_buffer_ = true;
  bool buffer_ready_ = false;
  bool clear_line_ = false;
  std::uint8_t drive_ = 0;
  std::uint8_t head_ = 0;

  std::array<std::uint8_t, 8> registers_{};
  std::uint8_t error_ = 0;
  std::uint8_t command_ = 0;
  Stage stage_ = Stage::kIdle;
  bool data_request_ = false;
  bool interrupt_ = false;
  int at_cylinder_ = 0;
  std::int64_t now_ = 0;
  std::int64_t event_ = kNever;
};

} // namespace vitrine::cores::apricot

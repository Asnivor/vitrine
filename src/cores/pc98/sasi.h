// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) 1999-2025, NP2 developer team
// Derived from: Neko Project II kai @ 5939e0c6d5 cbus/sasiio.c
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/pc98/hard_disk_image.h"

#include <array>
#include <cstdint>

namespace vitrine::cores::pc98 {

// The SASI hard disk interface at ports 80 and 82, with one or two drives of 256-byte sectors: interrupt 9 and DMA
// channel 0. Time is master ticks.
class Sasi {
public:
  static constexpr int kDrives = 2;

  // The drives, lent; null for none.
  void connect(int drive, HardDiskImage* disk) { disks_[static_cast<std::size_t>(drive)] = disk; }

  void reset();
  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return event_; }
  std::uint8_t read(int port, std::int64_t time);
  void write(int port, std::uint8_t value, std::int64_t time);

  [[nodiscard]] bool interrupt() const { return interrupt_ && (control_ & kInterruptEnable) != 0; }
  [[nodiscard]] bool data_request() const;
  std::uint8_t dma_read(std::int64_t time) { return take_data(time); }
  void dma_write(std::uint8_t value, std::int64_t time) { put_data(value, time); }
  // The DMA channel's count has run out. The BIOS rounds its lengths up to whole sectors, so the interface has to see
  // the rest of the last one through by itself.
  void terminal_count(std::int64_t time);
  [[nodiscard]] bool active() const { return phase_ != Phase::Free; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kInterruptEnable = 0x01;
  static constexpr int kDmaEnable = 0x02;
  static constexpr int kSectorBytes = 256;

  enum class Phase : std::uint8_t { Free, Command, Parameters, Read, Write, Reply, Status, Message };

  void execute(std::int64_t time);
  // The command ends, a little later: with an error if there is one.
  void finish(int error, std::int64_t time);
  void start(Phase phase, std::int64_t time);
  void step(std::int64_t time);
  bool in_range();
  std::uint8_t take_data(std::int64_t time);
  void put_data(std::uint8_t value, std::int64_t time);
  [[nodiscard]] HardDiskImage* disk() const { return disks_[static_cast<std::size_t>(drive_)]; }
  [[nodiscard]] std::uint8_t switches() const;

  std::array<HardDiskImage*, kDrives> disks_{};
  Phase phase_ = Phase::Free;
  bool ready_ = false; // REQ
  bool ending_ = false;
  bool interrupt_ = false;
  std::int64_t event_ = INT64_MAX;
  std::uint8_t control_ = 0;
  std::array<std::uint8_t, 10> command_{};
  std::array<std::uint8_t, kSectorBytes> buffer_{};
  int position_ = 0;
  int reply_bytes_ = 0;
  int drive_ = 0;
  std::uint32_t block_ = 0;
  int blocks_left_ = 0;
  std::uint8_t error_ = 0;
};

} // namespace vitrine::cores::pc98

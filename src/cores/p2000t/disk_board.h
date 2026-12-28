// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/disk_station.h"
#include "devices/io/z80ctc/z80ctc.h"

#include <cstdint>

namespace vitrine::cores::p2000t {

// The floppy half of the P2000's extension board: a uPD765 and two 5.25-inch drives, which it calls 1 and 2. The Z80
// moves each byte itself, by the chip's DMA request and acknowledge; the chip's interrupt and the board's own "no disk is
// turning" go to channels 0 and 1 of the CTC beside it.
//
// From the P2000 Field Support Manual (Philips, 1981), section 3.3.2 and figure 3.14.
class DiskBoard {
public:
  static constexpr std::uint8_t kStatus = 0x8C;
  static constexpr std::uint8_t kData = 0x8D;
  static constexpr std::uint8_t kLatch = 0x90;

  DiskBoard(devices::Z80Ctc& ctc, std::int64_t clock_hz);
  DiskBoard(const DiskBoard&) = delete;
  DiskBoard& operator=(const DiskBoard&) = delete;

  void reset(std::int64_t now);
  void catch_up(std::int64_t now);
  // Whether it has to be caught up as time passes, for its interrupts.
  [[nodiscard]] bool running() const { return (latch_ & kEnable) != 0; }

  [[nodiscard]] std::uint8_t read(std::uint8_t port, std::int64_t now);
  void write(std::uint8_t port, std::uint8_t value, std::int64_t now);

  [[nodiscard]] Upd765Station& station() { return station_; }
  [[nodiscard]] const Upd765Station& station() const { return station_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint8_t kAcknowledge = 0x01; // kData is the byte asked for, and not the chip's registers
  static constexpr std::uint8_t kTerminalCount = 0x02;
  static constexpr std::uint8_t kEnable = 0x04; // clear: the chip is held in reset
  static constexpr std::uint8_t kMotor = 0x08;

  devices::Z80Ctc& ctc_;
  Upd765Station station_;
  const std::int64_t patience_; // how long a read or write goes on without index pulses before the board says so
  std::uint8_t latch_ = 0;
  bool interrupt_ = false;
  std::int64_t waiting_since_ = -1; // -1: not waiting
  bool not_ready_ = false;
};

} // namespace vitrine::cores::p2000t

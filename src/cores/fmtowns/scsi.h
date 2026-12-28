// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Barry Rodewald, R. Belmont
// Derived from: MAME @ db241df3f0 src/devices/machine/fm_scsi.cpp (what the registers do to the bus)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/fmtowns/clock.h"
#include "devices/storage/scsi/disk/scsi_disk.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::fmtowns {

// Fujitsu's plain SCSI interface (ports C30h and C32h): registers for the bus's lines, an acknowledge that goes with each
// byte read or written, and DMA channel 1 for the data. Time is master ticks. The disk is number 0.
class Scsi {
public:
  void reset();
  [[nodiscard]] std::int64_t next_event() const;
  void run_to(std::int64_t time);

  [[nodiscard]] std::uint8_t read(int port, std::int64_t time, devices::ScsiMedium* medium);
  void write(int port, std::uint8_t value, std::int64_t time, devices::ScsiMedium* medium);
  [[nodiscard]] bool interrupt() const { return pending_ && (control_ & kInterruptEnable) != 0; }
  [[nodiscard]] bool data_request() const;
  [[nodiscard]] std::uint8_t dma_read(std::int64_t time, devices::ScsiMedium* medium);
  void dma_write(std::uint8_t value, std::int64_t time, devices::ScsiMedium* medium);
  [[nodiscard]] bool busy() const { return disk_.busy(); }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kReset = 0x01;
  static constexpr int kDma = 0x02;
  static constexpr int kSelect = 0x04;
  static constexpr int kAttention = 0x10;
  static constexpr int kInterruptEnable = 0x40;
  static constexpr std::int64_t kClock = kMicrosecond / 5;
  // An average seek and half a turn, 25 ms, and 1.25 MB/s asynchronous.
  static constexpr std::int64_t kAccess = 125'000;
  static constexpr std::int64_t kByte = 4;

  std::uint8_t handshake(std::uint8_t value, std::int64_t time, devices::ScsiMedium* medium);

  devices::ScsiDisk disk_{0, kAccess, kByte};
  std::uint8_t data_ = 0;
  std::uint8_t control_ = 0;
  bool pending_ = false; // the interrupt's flag
};

} // namespace vitrine::cores::fmtowns

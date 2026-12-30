// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Patrick Mackinlay
// Derived from: MAME @ db241df3f0 src/devices/machine/ncr5380.cpp, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/storage/scsi/bus_target/scsi_bus_target.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// NCR's 5380 SCSI controller as an initiator (README.md): the bus lines through its registers, arbitration, and the
// DMA send and receive that a Macintosh drives by hand ("pseudo-DMA"). It has up to seven disks on its bus.
class Ncr5380 {
public:
  static constexpr int kIds = 7;

  // A disk at an ID; null for none.
  void connect(int id, ScsiBusTarget* disk) { disks_[static_cast<std::size_t>(id)] = disk; }
  // The /RESET pin: the chip only, not the bus.
  void reset(std::uint64_t now);

  std::uint8_t read(int reg, std::uint64_t now);
  void write(int reg, std::uint8_t value, std::uint64_t now);
  [[nodiscard]] std::uint8_t peek(int reg) const;
  // The data register with /DACK: a byte of a DMA transfer.
  std::uint8_t dma_read(std::uint64_t now);
  void dma_write(std::uint8_t value, std::uint64_t now);

  // Brings the bus up to `now`.
  void advance(std::uint64_t now) { run(now); }
  [[nodiscard]] bool data_request() const { return data_request_; }
  [[nodiscard]] bool interrupt() const { return interrupt_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Transfer : std::uint8_t { kNone, kSend, kReceive };

  void run(std::uint64_t now);
  bool step();
  void clear_registers();
  void collect();
  void drive();
  [[nodiscard]] bool phase_matches() const { return targets_.phase() == (target_command_ & 7); }
  [[nodiscard]] std::uint8_t bus_data() const;
  [[nodiscard]] std::uint8_t bus_status() const;
  [[nodiscard]] std::uint8_t bus_and_status() const;

  std::array<ScsiBusTarget*, kIds> disks_{};
  ScsiTargetLines targets_;       // every target's lines together
  ScsiInitiatorLines initiator_;  // ours

  std::uint8_t output_ = 0;
  std::uint8_t command_ = 0;         // the initiator command register
  std::uint8_t mode_ = 0;
  std::uint8_t target_command_ = 0;
  std::uint8_t input_ = 0;
  std::uint8_t select_enable_ = 0;
  bool arbitrating_ = false;
  bool busy_error_ = false;
  bool interrupt_ = false;
  bool data_request_ = false;
  bool requested_ = false;  // REQ as last seen
  Transfer transfer_ = Transfer::kNone;
  bool byte_waiting_ = false;    // a byte to send has come from the processor
  bool dma_acknowledge_ = false;
};

} // namespace vitrine::devices

// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Sven Schnelle
// Derived from: MAME @ db241df3f0
//               src/devices/machine/mb87030.cpp (the registers, the interrupts and the transfer's rules)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/scsi/disk/scsi_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <climits>
#include <cstdint>

namespace vitrine::devices {

// Fujitsu's MB89352 SCSI protocol controller ("SPC") as an initiator, with one disk on its bus.
//
// Time is in the chip's clocks. The machine runs it with run_to() no later than next_event(), and passes the clock and
// the disk's medium with each access. Handshakes the chip makes itself take kByteClocks; ones the program makes through
// SCMD take as long as the program does. Being a target, reselection and the diagnosis mode's own bus are not modelled.
class Mb89352 {
public:
  // `disk` is the bus's only target.
  explicit Mb89352(ScsiDisk& disk) : disk_(disk) {}

  void reset();
  [[nodiscard]] std::uint8_t read(int reg, std::int64_t clock, ScsiMedium* medium);
  void write(int reg, std::uint8_t value, std::int64_t clock, ScsiMedium* medium);
  void run_to(std::int64_t clock, ScsiMedium* medium);
  [[nodiscard]] std::int64_t next_event() const;
  [[nodiscard]] bool irq() const;
  // A transfer by DMA can take or give a byte now.
  [[nodiscard]] bool data_request() const;
  // A transfer is under way, so data_request() may yet come.
  [[nodiscard]] bool transferring() const { return state_ == State::Transfer || state_ == State::Drain; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class State : std::uint8_t { Idle, Select, TimedOut, Transfer, Drain };

  static constexpr int kFifo = 8;
  static constexpr int kByteClocks = 4;

  void command(std::uint8_t value, std::int64_t clock, ScsiMedium* medium);
  void step(std::int64_t clock, ScsiMedium* medium);
  void complete();
  void acknowledge(std::uint8_t value);
  void release(std::int64_t clock, ScsiMedium* medium);
  void disconnect_if_free();
  void push(std::uint8_t value);
  std::uint8_t pull();

  ScsiDisk& disk_;
  std::uint8_t id_ = 7;
  std::uint8_t control_ = 0x80;
  std::uint8_t command_ = 0;
  std::uint8_t interrupts_ = 0;
  std::uint8_t diagnosis_ = 0;
  std::uint8_t error_ = 0;
  std::uint8_t phase_control_ = 0;
  std::uint8_t data_ = 0;
  std::uint8_t temporary_ = 0;
  std::uint32_t count_ = 0;
  std::array<std::uint8_t, kFifo> fifo_{};
  int fifo_head_ = 0;
  int fifo_size_ = 0;
  State state_ = State::Idle;
  std::int64_t ready_ = INT64_MAX; // when the state may go on
  bool connected_ = false;
  bool in_progress_ = false;
  bool attention_ = false; // to be asserted with a selection, or asserted
  bool acknowledging_ = false;
  bool by_dma_ = false;
};

} // namespace vitrine::devices

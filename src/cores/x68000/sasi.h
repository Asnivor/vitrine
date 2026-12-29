// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Barry Rodewald
// Derived from: MAME @ db241df3f0 src/mame/sharp/x68k_hdc.cpp (the registers and the commands the X68000 uses)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/x68000/disks.h"

#include <array>
#include <cstdint>

namespace vitrine::cores::x68000 {

// The first machines' SASI port with one hard disk of 256-byte blocks on it, at ID 0. Time is 200 MHz ticks.
class Sasi {
public:
  void reset();
  // A register, 0 to 3: data, status and select end, reset, select.
  [[nodiscard]] std::uint8_t read(int reg, std::int64_t time, HardDiskImage* disk);
  void write(int reg, std::uint8_t value, std::int64_t time, HardDiskImage* disk);

  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }
  // A data byte is waiting: the DMA controller's request.
  [[nodiscard]] bool data_request() const;
  // The status byte is waiting: the end of a command, which interrupts.
  [[nodiscard]] bool interrupt() const;
  [[nodiscard]] bool busy() const { return phase_ != Phase::Free; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Phase : std::uint8_t { Free, Selection, Command, DataIn, DataOut, Status, Message };

  void next(std::int64_t time, std::int64_t delay);
  void execute(std::int64_t time, HardDiskImage* disk);
  void finish(std::uint8_t status, std::int64_t time);
  [[nodiscard]] std::uint32_t block() const;

  Phase phase_ = Phase::Free;
  bool request_ = false;
  std::int64_t next_event_ = INT64_MAX;
  std::array<std::uint8_t, 6> command_{};
  std::array<std::uint8_t, HardDiskImage::kPiece> buffer_{};
  std::array<std::uint8_t, 4> sense_{};
  int position_ = 0;
  int length_ = 0;
  std::uint32_t block_ = 0;
  int blocks_left_ = 0;
  std::uint8_t status_ = 0;
};

} // namespace vitrine::cores::x68000

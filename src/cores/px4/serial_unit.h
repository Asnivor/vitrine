// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (C) Dirk Best
//
// Derived from: MAME @ db241df3f0
//               src/mame/epson/px4.cpp (GPL-2.0-or-later), its ART: the registers' bits and the speeds.

// The serial part of the PX-4's gate array GAPNIO. It works on whole characters, each as long as its bits take.

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <optional>

namespace vitrine::cores::px4 {

class SerialUnit {
public:
  explicit SerialUnit(int clock_hz) : clock_hz_(clock_hz) { reset(); }

  void reset();

  // The speed's number, from the control register's upper half.
  void set_speed(int number);
  void write_mode(std::uint8_t value);
  void write_command(std::uint8_t value);
  void write_data(std::uint8_t value, std::int64_t now);
  [[nodiscard]] std::uint8_t read_data();
  [[nodiscard]] std::uint8_t status() const { return status_; }
  [[nodiscard]] bool received() const;

  // Brings it up to `now`. A character that has gone out is returned.
  std::optional<std::uint8_t> run_to(std::int64_t now);
  // Whether a character can arrive now, and one that does.
  [[nodiscard]] bool can_receive(std::int64_t now) const;
  void receive(std::uint8_t value, std::int64_t now);

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] std::int64_t character(int baud) const { return static_cast<std::int64_t>(clock_hz_) * bits_ / baud; }

  const int clock_hz_;
  std::int32_t send_baud_ = 0;
  std::int32_t receive_baud_ = 0;
  std::int32_t bits_ = 0; // of a character with its start, parity and stop bits
  std::uint8_t command_ = 0;
  std::uint8_t status_ = 0;
  std::uint8_t waiting_ = 0; // the character in the output register
  std::uint8_t leaving_ = 0; // and the one on its way
  std::uint8_t arrived_ = 0xFF;
  std::int64_t sent_at_ = 0;
  std::int64_t next_arrival_ = 0;
};

} // namespace vitrine::cores::px4

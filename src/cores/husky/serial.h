// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::husky {

// A computer at the other end of the Husky's RS-232 cable, as people put programs into it: its user has a file ready,
// and presses a key to send it when the Husky waits. Bytes go as they are: a start bit, eight bits and two stop bits.
class FileSender {
public:
  FileSender(int clock_hz, int baud) : clock_hz_(clock_hz), baud_(baud) {}

  void insert(std::span<const std::uint8_t> file);
  [[nodiscard]] bool attached() const { return !file_.empty(); }
  void send(); // from the start
  void stop() { sending_ = false; }
  [[nodiscard]] bool sending() const { return sending_; }

  // A clock of the machine's processor.
  void tick();
  // The line as the Husky's receiver gives it: 1 when idle.
  [[nodiscard]] bool level() const { return level_; }

  void sync_state(emu::StateArchive& archive);

private:
  int clock_hz_;
  int baud_;
  std::vector<std::uint8_t> file_;
  std::uint32_t position_ = 0;
  std::uint32_t phase_ = 0; // of the bit, in clocks times the rate
  std::uint8_t bit_ = 0;
  bool sending_ = false;
  bool level_ = true;
};

// What hears the bytes the Husky sends, whose timer is the bits' clock.
class SerialListener {
public:
  void set_level(bool level, int bit_clocks);
  // A clock of the machine's processor. A byte, once its last bit is in.
  [[nodiscard]] std::optional<std::uint8_t> tick() {
    return left_ > 0 && --left_ == 0 ? sample() : std::nullopt;
  }

  void sync_state(emu::StateArchive& archive);

private:
  std::optional<std::uint8_t> sample();

  bool level_ = true;
  std::int32_t bit_clocks_ = 0;
  std::int32_t left_ = 0; // to the next sample; 0: none is due
  std::uint8_t bits_ = 0;
  std::uint8_t value_ = 0;
};

} // namespace vitrine::cores::husky

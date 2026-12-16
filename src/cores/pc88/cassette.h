// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/deck/tape_deck.h"

namespace vitrine::cores::pc88 {

// NEC cassette modem and the asynchronous subset of its 8251. The
// machine calls advance at each raster and before changing a port.
// The deck carries the original waveform in both directions.
class Cassette {
public:
  Cassette(devices::TapeDeck& deck, int clock) : deck_(deck), clock_(clock) {}
  void reset();
  void advance(std::int64_t now);
  void mode(int control, std::int64_t now);
  void command(int value);
  void transmit(int value);
  std::uint8_t receive();
  std::uint8_t status() const;
  bool motor() const { return motor_; }
  bool ready() const { return ready_; }
  bool carrier() const { return motor_ && deck_.playing() && level_; }
  void sync_state(emu::StateArchive& archive);

private:
  void edge(int duration);
  void tick(std::int64_t now);
  devices::TapeDeck& deck_;
  int clock_;
  std::int64_t previous_ = 0, edge_ = 0;
  int fraction_ = 0, ticks_ = 8, control_ = 0;
  int rx_ = 0, bits_ = -1, duration_ = 0, data_ = 0;
  int tx_ = 0, remaining_ = 0, position_ = 0;
  bool ready_ = false, level_ = false, motor_ = false, mark_ = true;
  bool output_ = false, expect_mode_ = true, enabled_ = false;
};
} // namespace vitrine::cores::pc88

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/deck/tape_deck.h"

namespace vitrine::cores::pc6001 {

// NEC cassette modem. N60-BASIC 1AE1 sends a command and a byte,
// then waits for the transmitter via the 8255. Advance once per T-state.
class Cassette {
public:
  Cassette(devices::TapeDeck& deck, int clock) : deck_(deck), clock_(clock) {}
  void reset();
  void advance(std::int64_t now);
  void motor(bool on, std::int64_t now);
  void command(int value);
  std::uint8_t receive();
  bool motor() const { return motor_; }
  bool ready() const { return ready_; }
  bool busy() const { return remaining_ != 0; }
  void sync_state(emu::StateArchive& archive);

private:
  void edge(int duration);
  void tick(std::int64_t now);
  devices::TapeDeck& deck_;
  int clock_;
  std::int64_t previous_ = 0, edge_ = 0;
  int fraction_ = 0, ticks_ = 4;
  int rx_ = 0, bits_ = -1, duration_ = 0, data_ = 0;
  int tx_ = 0, remaining_ = 0, position_ = 0;
  bool ready_ = false, level_ = false, motor_ = false, mark_ = true;
  bool output_ = false, expect_data_ = false, enabled_ = false;
};
} // namespace vitrine::cores::pc6001

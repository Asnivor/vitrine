// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// The 1801VP1-014 (К1801ВП1-014), the keyboard controller of the Elektronika BK: a gate array that waits for one key of
// a 10 by 8 matrix to close, turns its place and the shift keys into a seven-bit code and asks for an interrupt. It has
// no clock and doesn't scan: two capacitors time the contacts' bounce, and while one key is down it sees no other.
//
// What it does is described in github.com/1801BM1/k1801 (folder 014, CC-BY 3.0); the codes and the choice of the vector
// are what that project's netlist of the chip gives for all 80 places and 16 combinations of its shift inputs.
class K1801Vp014 {
public:
  static constexpr int kLines = 10;  // X0 to X9
  static constexpr int kColumns = 8; // Y0, which is the ground, to Y7
  static constexpr int kNoKey = -1;

  static constexpr std::uint16_t kReady = 0x80;    // of the status register
  static constexpr std::uint16_t kDisabled = 0x40; // the interrupt's mask

  static constexpr std::uint16_t kVector = 0060;
  static constexpr std::uint16_t kAlternateVector = 0274;

  struct Shifts {
    bool shift = false;     // SHIFT
    bool control = false;   // CTRL
    bool alternate = false; // EC2, АР2: the second vector
    bool capitals = false;  // EC1: capital letters without a shift
  };
  struct Code {
    std::uint8_t value = 0;
    std::uint16_t vector = kVector;
  };
  [[nodiscard]] static Code code_of(int line, int column, const Shifts& shifts);

  // `bounce` is how long the capacitor takes to pass a key on, in the units of every `now` below.
  void set_bounce(std::int64_t bounce) { bounce_ = bounce; }

  void power_on();
  // INIT. A key that is still down is taken in again.
  void bus_reset(std::int64_t now);

  // The one key the matrix shows, as line * 8 + column, or kNoKey.
  void set_key(int key, const Shifts& shifts, std::int64_t now);
  [[nodiscard]] int key() const { return key_; }
  // Since when it has been down, for the BK's own view of the same capacitor.
  [[nodiscard]] std::int64_t key_since() const { return key_since_; }

  // 177660 and 177662.
  [[nodiscard]] std::uint16_t status(std::int64_t now);
  void write_status(std::uint16_t value);
  [[nodiscard]] std::uint16_t read_data(std::int64_t now);
  [[nodiscard]] std::uint16_t peek_data() const { return code_.value; }

  [[nodiscard]] bool interrupt(std::int64_t now);
  // The acknowledge cycle, which gives the vector.
  std::uint16_t acknowledge();

  void sync_state(emu::StateArchive& archive);

private:
  void update(std::int64_t now);

  std::int64_t bounce_ = 0;
  int key_ = kNoKey;
  std::int64_t key_since_ = 0;
  Shifts shifts_;
  bool taken_ = false; // the key that is down has given its code
  Code code_;
  bool ready_ = false;
  bool disabled_ = false;
  bool acknowledged_ = false;
};

} // namespace vitrine::devices

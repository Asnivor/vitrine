// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// IBM's PS/2 mouse as the computer sees it: its commands and its three-byte reports. The link is as bytes, not bits.
// Written from IBM's PS/2 Hardware Interface Technical Reference, "Mouse".
class Ps2Mouse {
public:
  static constexpr std::uint8_t kLeft = 1;
  static constexpr std::uint8_t kRight = 2;
  static constexpr std::uint8_t kMiddle = 4;

  Ps2Mouse() { power_on(); }

  void power_on(); // a self-test, then AAh and 00h

  // Movement in counts, to the right and up, and the buttons that are down.
  void move(int x, int y);
  void set_buttons(std::uint8_t buttons);
  void advance(int microseconds);

  [[nodiscard]] bool has_byte() const { return count_ > 0; }
  std::uint8_t take_byte();
  void receive(std::uint8_t value);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kSelfTestMicroseconds = 300'000;
  static constexpr int kMostMovement = 255;

  void set_defaults();
  void put(std::uint8_t value);
  void report();

  std::array<std::uint8_t, 16> buffer_{};
  int count_ = 0;
  int self_test_ = 0;
  std::uint8_t command_ = 0; // one that waits for its parameter
  std::uint8_t last_sent_ = 0;
  std::uint8_t rate_ = 100; // reports a second
  std::uint8_t resolution_ = 2;
  bool scaling_ = false;
  bool enabled_ = false;
  bool remote_ = false;
  bool wrap_ = false;
  int x_ = 0;
  int y_ = 0;
  std::uint8_t buttons_ = 0;
  bool changed_ = false; // since the last report
  int until_report_ = 0;
};

} // namespace vitrine::devices

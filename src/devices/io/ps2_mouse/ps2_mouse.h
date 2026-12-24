// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// The IBM PS/2's mouse, on the keyboard controller's second port (../i8042): three buttons, and packets of three bytes
// up to 200 times a second. The machine carries the bytes between the two.
class Ps2Mouse {
public:
  enum Button : std::uint8_t { kLeft = 1, kRight = 2, kMiddle = 4 };

  Ps2Mouse() { power_on(); }

  void power_on();
  // How far it has moved, right and down, and the buttons that are held now.
  void move(int x, int y, std::uint8_t buttons);
  void advance(int microseconds);

  // From the system.
  void receive(std::uint8_t value);
  // To the system.
  [[nodiscard]] bool has_byte() const { return count_ > 0; }
  std::uint8_t take_byte();

  void sync_state(emu::StateArchive& archive);

private:
  void set_defaults();
  void put(std::uint8_t value);
  void put_packet();
  void execute(std::uint8_t command);
  void take_parameter(std::uint8_t value);
  [[nodiscard]] int scaled(int distance) const;

  std::array<std::uint8_t, 8> queue_{};
  std::uint8_t count_ = 0;
  std::uint8_t last_ = 0;    // sent, for a request to send it again
  std::uint8_t command_ = 0; // one that waits for its parameter
  bool wrap_ = false;
  bool remote_ = false;
  bool enabled_ = false;
  bool double_scale_ = false;
  std::uint8_t resolution_ = 2;
  std::uint8_t rate_ = 100;
  int x_ = 0;
  int y_ = 0;
  std::uint8_t buttons_ = 0;
  std::uint8_t reported_ = 0;
  int test_time_ = 0;   // until the self-test is over
  int sample_time_ = 0; // until the next packet may go
};

} // namespace vitrine::devices

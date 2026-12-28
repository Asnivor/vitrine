// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/sega/sms_m.cpp (how the Game Gear's screen shows a Master System's picture),
// copyright-holders Wilbert Pol, Charles MacDonald, Mathis Rosenhauer, Brad Oliver, Michael Luong, Fabio Priuli,
// Enik Land

#pragma once

#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// What a Game Gear has that a Master System doesn't: the socket for a cable, and an LCD.
namespace vitrine::cores::sms {

// The socket's seven lines, each of which can be an input or an output, and the serial line on two of them. Nothing
// but a control pad can be on it here, so what is sent goes nowhere and nothing comes.
class GearSocket {
public:
  void reset() { *this = GearSocket{}; }

  // Ports 01h to 05h. `inputs` is what is put on the seven lines from outside, `clock` the processor's.
  [[nodiscard]] std::uint8_t read(std::uint8_t port, std::uint8_t inputs, std::int64_t clock) const;
  void write(std::uint8_t port, std::uint8_t value, std::int64_t clock);
  [[nodiscard]] std::uint8_t lines(std::uint8_t inputs) const;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint8_t kLines = 0x7F;

  std::uint8_t data_ = kLines;
  std::uint8_t inputs_ = 0xFF; // a one for each input; the highest forbids the interrupt
  std::uint8_t sent_ = 0;
  std::uint8_t control_ = 0;
  std::int64_t sent_at_ = 0; // when the byte is out
};

// The LCD of 160 by 144 dots, each three stripes of red, green and blue side by side.
class GearScreen {
public:
  static constexpr int kWidth = 160;
  static constexpr int kHeight = 144;

  GearScreen();

  // A Game Gear cartridge's picture: the dots as they are, from the first that shows.
  void show(const std::uint32_t* first, std::ptrdiff_t pitch);
  // A Master System's: 240 by 216 dots of it, three to two both ways. `picture` is its first dot, inside its border.
  void show_master_system(const std::uint32_t* picture, std::ptrdiff_t pitch);
  // A real one is slow, and puts two pictures together.
  void set_slow(bool slow);

  [[nodiscard]] const std::uint32_t* pixels() const { return slow_ ? mixed_.data() : now_.data(); }

private:
  void finish();

  bool slow_ = false;
  std::vector<std::uint32_t> now_;
  std::vector<std::uint32_t> before_;
  std::vector<std::uint32_t> mixed_;
};

} // namespace vitrine::cores::sms

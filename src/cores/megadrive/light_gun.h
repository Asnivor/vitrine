// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// What the guns answer is from Eke-Eke's notes "Sega Genesis Lightguns" (2008) and Ben Ryves's measurements of a
// Menacer's receiver and of the Justifier's lines (benryves.com, March and April 2020). No code of theirs is used.

#pragma once

#include "emu/controller.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::cores::megadrive {

// A gun in a player's hand: where it points in the picture, and its buttons.
class GunHand {
public:
  static constexpr int kAimMost = 1023;
  enum Button : std::uint8_t { kB = 1, kTrigger = 2, kC = 4, kStart = 8 }; // as the Menacer's four lines have them

  GunHand(emu::ControllerDefinition& controller, int number);
  void sample(const emu::InputFrame& input);

  [[nodiscard]] unsigned held() const { return held_; }
  [[nodiscard]] int aim_x() const { return aim_[0]; }
  [[nodiscard]] int aim_y() const { return aim_[1]; }

  void sync_state(emu::StateArchive& archive);

private:
  std::array<std::size_t, 2> axes_{};
  std::array<std::size_t, 4> buttons_{};
  std::array<std::int32_t, 2> aim_{kAimMost / 2, kAimMost / 2};
  std::uint8_t held_ = 0;
};

// Sega's Menacer. The gun sends its receiver a pulse for each line on which it sees light, and the receiver counts
// them: at the eighth TH falls, and stays down until the console raises TR, which sets the count to nought. When TR
// falls while TL is high the gun sends as many pulses as its buttons' number, so that the count is the buttons.
class Menacer {
public:
  void reset() { *this = {}; }
  [[nodiscard]] std::uint8_t lines() const;
  void set_lines(bool tr, bool tl, unsigned held);
  void light(); // on a line

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint8_t kEnough = 8;

  bool tr_ = true;
  bool tl_ = true;
  std::uint8_t count_ = 0;
};

// Konami's two Justifiers, the second of which is plugged into the first. TR chooses one and TL switches them off; then
// the two lower lines are TH's opposite, by which a program knows them. TH falls for a moment at each line with light.
class Justifiers {
public:
  void reset() { *this = {}; }
  [[nodiscard]] std::uint8_t lines(unsigned first_held, unsigned second_held, std::int64_t clock) const;
  void set_lines(bool th, bool tr, bool tl);
  void light(int gun, std::int64_t clock);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::int64_t kPulse = 20; // of the 68000's clocks; not measured

  bool th_ = true;
  bool tr_ = true;
  bool tl_ = true;
  std::int64_t dark_at_ = 0;
};

} // namespace vitrine::cores::megadrive

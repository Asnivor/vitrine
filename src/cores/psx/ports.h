// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::psx {

struct Pad {
  enum class Kind { None, Digital, DualShock, DualAnalog, Joystick, Mouse, Negcon, Guncon, Justifier, Dance };
  Kind kind = Kind::None;
  unsigned buttons = 0;
  std::array<std::uint8_t, 4> sticks{128, 128, 128, 128};
  std::array<std::uint8_t, 6> motors{255, 255, 255, 255, 255, 255};
  unsigned small = 0, large = 0;
  bool analog = false, green = false, held = false, locked = false, config = false;
  unsigned x = 0, y = 0;
  bool light = false;

  void toggle(bool pressed);
  unsigned id() const;
  void sync_state(emu::StateArchive& archive);
};

class Ports {
public:
  static constexpr unsigned kCardBytes = 128 * 1024;
  using Card = std::array<std::uint8_t, kCardBytes>;
  struct Reply {
    unsigned value = 255;
    bool ack = false;
  };

  std::array<Pad, 8> pads{};
  std::array<bool, 2> multitap{}, present{};
  std::array<Card, 2> cards{};
  bool polled = false;
  static void format(Card& card);
  void reset();
  void card_changed(unsigned port) {
    flags_[port] = 8;
    deselect();
  }
  void deselect() { position_ = 0; }
  Reply transfer(unsigned port, unsigned value);
  void sync_state(emu::StateArchive& archive);

private:
  unsigned pad_byte(Pad& pad, unsigned at, unsigned value);
  unsigned card_byte(unsigned port, unsigned value);
  unsigned position_ = 0, device_ = 0, player_ = 0, length_ = 0;
  unsigned command_ = 0, parameter_ = 0, id_ = 0, previous_ = 0;
  unsigned sector_ = 0, checksum_ = 0, result_ = 0;
  std::array<std::uint8_t, 128> buffer_{};
  std::array<unsigned, 2> flags_{8, 8};
  std::array<bool, 2> all_{true, true};
  bool long_reply_ = false;
};

} // namespace vitrine::cores::psx

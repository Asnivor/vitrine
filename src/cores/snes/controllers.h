// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/controller/* (what each answers)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/io/barcode/barcode.h"
#include "emu/controller.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::cores::snes {

enum class PortDevice : std::uint8_t {
  None,
  Pad,
  Mouse,
  Multitap,   // four pads
  TwinTap,    // Yonezawa / PartyRoom 21, two one-button units
  SuperScope, // Nintendo's light gun
  Justifier,  // Konami's, with room for a second one
  Barcodes,   // Epoch's interface for its Barcode Battler II
};

// What a player holds: a pad's twelve buttons, in the order they are sent.
class Player {
public:
  enum Button : std::uint16_t {
    kUp = 0x010,
    kDown = 0x020,
    kLeft = 0x040,
    kRight = 0x080,
  };
  Player(emu::ControllerDefinition& controller, int number);
  void sample(const emu::InputFrame& input);
  [[nodiscard]] unsigned held() const { return held_; }
  void sync_state(emu::StateArchive& archive);

private:
  std::array<std::size_t, 12> buttons_{};
  std::uint16_t held_ = 0;
};

// A mouse in the hand: its two buttons, and how far it has been moved since it was last asked.
class MouseHand {
public:
  MouseHand(emu::ControllerDefinition& controller, int number);
  void sample(const emu::InputFrame& input);
  [[nodiscard]] bool left() const { return left_; }
  [[nodiscard]] bool right() const { return right_; }
  [[nodiscard]] std::array<int, 2> take_movement();
  void sync_state(emu::StateArchive& archive);

private:
  std::size_t left_button_;
  std::size_t right_button_;
  std::array<std::size_t, 2> axes_;
  bool left_ = false;
  bool right_ = false;
  std::array<int, 2> moved_{};
};

// A light gun in the hand: where it points, in the picture's dots, and its buttons.
class GunHand {
public:
  static constexpr std::size_t kMostButtons = 4;
  // The names of its buttons; empty ones aren't there.
  GunHand(emu::ControllerDefinition& controller, const std::string& name, const std::array<const char*, 4>& buttons);
  void sample(const emu::InputFrame& input);
  [[nodiscard]] bool held(std::size_t button) const { return (held_ >> button & 1) != 0; }
  [[nodiscard]] int x() const { return x_; }
  [[nodiscard]] int y() const { return y_; }
  void sync_state(emu::StateArchive& archive);

private:
  std::array<std::size_t, kMostButtons> buttons_{};
  std::size_t count_ = 0;
  std::array<std::size_t, 2> axes_{};
  std::uint8_t held_ = 0;
  std::int32_t x_ = 0;
  std::int32_t y_ = 0;
};

// Everything that can be held.
struct Hands {
  explicit Hands(emu::ControllerDefinition& controller);
  void sample(const emu::InputFrame& input);
  void sync_state(emu::StateArchive& archive);

  std::array<Player, 5> players;
  std::array<MouseHand, 2> mice;
  GunHand scope;
  std::array<GunHand, 2> justifiers;
  std::array<std::size_t, 2> twin_tap_buttons{};
  std::array<bool, 2> twin_tap_held{};
};

// One of the console's two ports, with what is plugged in.
class Port {
public:
  // `players` are the device's: one, or four.
  void plug(PortDevice device, std::array<const Player*, 4> players, MouseHand& mouse, const Hands& hands,
            bool two_guns);
  void power_on();

  void latch(bool on);
  // Two lines, and then the next bits.
  [[nodiscard]] unsigned read(bool select);

  // The dot of the picture that a light gun sees now, if it is one. `lines` is the picture's height.
  struct Target {
    bool there = false;
    int x = 0;
    int y = 0;
  };
  [[nodiscard]] Target target(int lines) const;

  // A card has gone through a Barcode Battler that is here.
  [[nodiscard]] bool reads_cards() const { return device_ == PortDevice::Barcodes; }
  void send(const devices::Barcode& card);

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] unsigned pad_bit(std::size_t which) const;
  [[nodiscard]] unsigned read_mouse();
  [[nodiscard]] unsigned read_justifier() const;
  void latch_mouse();
  void look_at_scope();
  [[nodiscard]] unsigned read_barcode();

  PortDevice device_ = PortDevice::None;
  std::array<const Player*, 4> players_{};
  MouseHand* mouse_ = nullptr;
  const Hands* hands_ = nullptr;
  bool two_guns_ = false;

  bool latched_ = false;
  std::array<std::uint8_t, 2> count_{}; // the bits that are out: of the multitap's two pairs
  // the mouse
  std::uint8_t speed_ = 0;
  std::uint32_t mouse_bits_ = 0; // the first is the uppermost
  // Yonezawa / PartyRoom 21's Twin Tap
  std::uint16_t twin_tap_bits_ = 0;
  // the Super Scope
  std::uint8_t scope_bits_ = 0; // the first is the lowest
  bool turbo_ = false;
  bool turbo_held_ = false;
  bool trigger_held_ = false;
  bool pause_held_ = false;
  // the Justifier
  bool second_gun_ = false;
  // the Barcode Battler
  std::array<std::uint8_t, 13> card_{};
  bool has_card_ = false;
};

} // namespace vitrine::cores::snes

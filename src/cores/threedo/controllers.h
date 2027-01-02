// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// What each controller sends is from 3dodev.com's page on the player bus and from what the drivers and the light gun
// example of the 3DO's system software expect. No code of theirs is used.

#pragma once

#include "emu/controller.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::threedo {

// What a player holds. The controllers hang one behind the other, and each sends its bytes, the first of which says
// what it is.
class Hand {
public:
  enum class Kind : std::uint8_t { Pad, Mouse, Gun, Stick };
  static constexpr std::size_t kMostBytes = 9; // the joystick's

  Hand(emu::ControllerDefinition& controller, int player, Kind kind);

  // The input for a frame. A mouse keeps its way until the console has read it.
  void sample(const emu::InputFrame& input, bool was_read);
  // Adds its bytes to those of the ones before it.
  void send(std::vector<std::uint8_t>& bytes) const;

  [[nodiscard]] static Kind kind_of(std::string_view setting);

  void sync_state(emu::StateArchive& archive);

private:
  void send_pad(std::vector<std::uint8_t>& bytes) const;
  void send_mouse(std::vector<std::uint8_t>& bytes) const;
  void send_gun(std::vector<std::uint8_t>& bytes) const;
  void send_stick(std::vector<std::uint8_t>& bytes) const;
  [[nodiscard]] bool held(std::size_t button) const { return (held_ >> button & 1) != 0; }

  Kind kind_;
  std::vector<std::size_t> buttons_;
  std::vector<std::size_t> axes_;
  std::uint16_t held_ = 0;
  std::array<std::int32_t, 3> places_{}; // the axes, or how far the mouse has gone
};

} // namespace vitrine::cores::threedo

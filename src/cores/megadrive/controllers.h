// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause AND ISC
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/md/controller/ (the pads, a port's registers), Copyright (c) 2004-2025 ares
// team, Near et al Derived from: MAME @ db241df3f0 src/devices/bus/sms_ctrl/teamplayer.cpp, mouse.cpp (what the Team
// Player and the mouse answer), copyright-holders Vas Crabb

#pragma once

#include "cores/megadrive/light_gun.h"
#include "emu/controller.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::megadrive {

// The seven lines of a port, as its data register has them.
constexpr std::uint8_t kTh = 0x40;
constexpr std::uint8_t kTr = 0x20;
constexpr std::uint8_t kTl = 0x10;

// What a player holds: a pad's twelve buttons, and a mouse.
class Player {
public:
  enum Button : std::uint16_t {
    kUp = 0x001,
    kDown = 0x002,
    kLeft = 0x004,
    kRight = 0x008,
    kB = 0x010,
    kC = 0x020,
    kA = 0x040,
    kStart = 0x080,
    kZ = 0x100,
    kY = 0x200,
    kX = 0x400,
    kMode = 0x800,
  };

  Player(emu::ControllerDefinition& controller, int number);
  void sample(const emu::InputFrame& input);

  [[nodiscard]] unsigned held() const { return held_; }
  // How far the mouse has been moved since it was last asked: to the right, and up.
  [[nodiscard]] std::array<int, 2> take_movement();

  void sync_state(emu::StateArchive& archive);

private:
  std::array<std::size_t, 12> buttons_{};
  std::array<std::size_t, 2> axes_{};
  bool has_mouse_ = false;
  std::uint16_t held_ = 0;
  std::array<int, 2> moved_{};
};

// A pad with three buttons or six. The console's TH line chooses which of them can be seen; the six-button pad counts
// how often it rises.
class Pad {
public:
  void set_six(bool six) { six_ = six; }
  [[nodiscard]] bool six() const { return six_; }
  [[nodiscard]] bool th() const { return th_; }
  // The six lower lines, low for what is pressed.
  [[nodiscard]] std::uint8_t lines(unsigned held, std::int64_t clock) const;
  void set_th(bool high, std::int64_t clock);

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] int count(std::int64_t clock) const;

  bool six_ = false;
  bool th_ = true;
  std::uint8_t rises_ = 0;
  std::int64_t rose_ = 0;
};

// Sega's mouse: nine nibbles, each asked for by TR and answered by TL some time later.
class Mouse {
public:
  void reset() { *this = {}; }
  [[nodiscard]] std::uint8_t lines(Player& player, std::int64_t clock);
  void set_lines(bool th, bool tr, Player& player, std::int64_t clock);

  void sync_state(emu::StateArchive& archive);

private:
  void settle(Player& player, std::int64_t clock);

  bool th_ = true;
  bool tr_ = true;
  std::uint8_t out_ = 0x30;
  std::uint8_t place_ = 0;
  std::uint8_t busy_ = 0; // 1: the nibble comes next; 2: TL
  bool answering_ = true; // the TR that is being answered
  std::int64_t due_ = 0;
  std::array<int, 2> moved_{};
};

// Sega's adapter for four pads: which there are, then the buttons of each, a nibble at a time.
class TeamPlayer {
public:
  void reset() { *this = {}; }
  [[nodiscard]] std::uint8_t lines() const { return out_; }
  void set_lines(bool th, bool tr, std::span<const Player* const, 4> players, bool six);

  void sync_state(emu::StateArchive& archive);

private:
  void next(bool tr);

  bool th_ = true;
  bool tr_ = true;
  bool six_ = false;
  std::uint8_t out_ = 0x33;
  std::uint8_t place_ = 0;
  std::array<std::uint16_t, 4> held_{}; // as when it was chosen
};

enum class PortDevice : std::uint8_t {
  None,
  Pad,
  Mouse,
  Team,
  FourWay,       // Electronic Arts' adapter, whose plugs are in both ports
  FourWaySelect, // and the second of them
  Menacer,
  Justifier,
};

// One of the console's three ports: its registers, and what is plugged in.
class Port {
public:
  // `players` are those of the device: one, or four.
  void plug(PortDevice device, std::array<Player*, 4> players, bool six);
  // For the Four-Way Play: the port whose lines choose the player.
  void set_selector(const Port* other) { selector_ = other; }
  void set_hands(const std::array<GunHand, 2>* hands) { hands_ = hands; }
  [[nodiscard]] PortDevice device() const { return device_; }
  // A gun sees light. Whether the console hears of it: TH falls, and may interrupt.
  bool light(int gun, std::int64_t clock);
  void power_on();

  [[nodiscard]] std::uint8_t read_data(std::int64_t clock);
  void write_data(std::uint8_t value, std::int64_t clock);
  [[nodiscard]] std::uint8_t control() const { return control_; }
  void write_control(std::uint8_t value, std::int64_t clock);

  // The serial registers are only kept.
  std::uint8_t serial_out = 0xFF;
  std::uint8_t serial_control = 0;

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] std::uint8_t device_lines(std::int64_t clock);
  void update(std::int64_t clock);

  PortDevice device_ = PortDevice::None;
  std::array<Player*, 4> players_{};
  bool six_ = false;
  const Port* selector_ = nullptr;
  std::uint8_t control_ = 0; // which lines the console drives; the upper bit lets TH interrupt
  std::uint8_t latch_ = 0x7F;
  std::uint8_t lines_ = 0x7F;
  std::array<Pad, 4> pads_{};
  Mouse mouse_;
  TeamPlayer team_;
  Menacer menacer_;
  Justifiers justifiers_;
  const std::array<GunHand, 2>* hands_ = nullptr;
};

} // namespace vitrine::cores::megadrive

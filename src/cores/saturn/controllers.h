// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 StrikerX3 and Ymir contributors
// Derived from: Ymir @ d82da4045e libs/ymir-core/src/ymir/hw/smpc/peripheral/*, include/ymir/hw/smpc/peripheral/*
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::cores::saturn {

// What has a plug for the Saturn's sockets.
enum class Peripheral : std::uint8_t { None, Pad, Analog, Wheel, Stick, TwoSticks, Mouse, Gun };

// One of them, as the player holds it.
struct Held {
  // As a pad sends them, with 0 for a button that is down. The three lowest are always 1.
  enum Button : std::uint16_t {
    kRight = 0x8000,
    kLeft = 0x4000,
    kDown = 0x2000,
    kUp = 0x1000,
    kStart = 0x0800,
    kA = 0x0400,
    kC = 0x0200,
    kB = 0x0100,
    kR = 0x0080,
    kX = 0x0040,
    kY = 0x0020,
    kZ = 0x0010,
    kL = 0x0008,
  };
  std::uint16_t buttons = 0xFFFF;
  // The stick's and triggers' places: x, y, left, right; a flight stick's x, y, throttle, twice; a wheel's x.
  std::array<std::uint8_t, 6> axes{0x80, 0x80, 0, 0x80, 0x80, 0};
  // How far a mouse has moved, or where a gun points at the picture, -1 for past it.
  int x = 0, y = 0;
  bool left = false, middle = false, right = false;
  [[nodiscard]] bool down(Button button) const { return (buttons & button) == 0; }
};

// A socket with a controller in it, or a box with sockets for six more. The console's manager asks them, or the program
// does so itself, by the socket's seven lines.
class Socket {
public:
  static constexpr std::size_t kPlaces = 6;

  void plug(std::size_t place, Peripheral kind) { places_[place].kind = kind; }
  void set_box(bool on) { box_ = on; }
  [[nodiscard]] Peripheral kind(std::size_t place) const { return places_[place].kind; }
  // A mouse's way adds up until it is asked for.
  void hold(std::size_t place, const Held& held);

  // What the manager says about the socket, after what is there already.
  void report(std::vector<std::uint8_t>& out);

  // The lines that the program drives are 1 in `outputs`. Gives what is on all seven.
  std::uint8_t exchange(std::uint8_t outputs, std::uint8_t value, bool latch);
  // Where a gun points at, if there is one: past the picture with -1.
  [[nodiscard]] bool gun(int& x, int& y) const;

  void sync_state(emu::StateArchive& archive);

private:
  struct Place {
    Peripheral kind = Peripheral::None;
    Held held;
  };
  static void describe(Place& place, std::vector<std::uint8_t>& out);
  static std::uint8_t mouse_flags(Place& place, int& x, int& y);
  std::uint8_t hand_over(std::uint8_t value);

  std::array<Place, kPlaces> places_{};
  bool box_ = false;
  // The exchange nibble by nibble that all but the plain pad have.
  std::vector<std::uint8_t> nibbles_;
  std::uint8_t at_ = 0;
  bool echo_ = false;
  bool reloading_ = false;
};

} // namespace vitrine::cores::saturn

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::atarist {

// What the keyboard's processor does with its own ROM, for when that ROM isn't there: the commands it takes and the
// reports it sends, byte by byte, from Atari's "Intelligent Keyboard (ikbd) Protocol" (26 February 1985), and from
// comparing its answers with the ROM's where that says too little (tests/ikbd_tests.cpp). It can't run the few programs
// that games and demos load into the real one.
class IkbdProtocol {
public:
  struct Inputs {
    std::array<bool, 128> keys{};           // by the code each sends
    std::array<std::uint8_t, 2> joystick{}; // up 1, down 2, left 4, right 8; fire 80
    bool left = false;                      // the mouse's
    bool right = false;
    int dx = 0; // since the last time
    int dy = 0;
  };

  void reset();
  // A byte from the computer.
  void receive(std::uint8_t byte);
  // How long a byte takes on the line has passed: what is sent next, or nothing (-1).
  [[nodiscard]] int next_byte();
  // Looks at the keys and the ports, once a millisecond.
  void poll(const Inputs& now);

  void sync_state(emu::StateArchive& archive);

private:
  enum class Mouse : std::uint8_t { Relative, Absolute, Keys };
  enum class Stick : std::uint8_t { Events, Asked, Monitor, Fire, Keys };
  // Whose port 0 and the two buttons are: the last command about either decides.
  enum class Port : std::uint8_t { Mouse, Joystick, Nobody };

  void execute();
  void send(std::initializer_list<std::uint8_t> bytes);
  void status(std::initializer_list<std::uint8_t> bytes);
  void poll_mouse(const Inputs& now);
  void poll_joysticks(const Inputs& now);
  void report_joystick(std::size_t port, std::uint8_t now);
  void poll_joystick_keys();
  void count_time();

  std::array<std::uint8_t, 256> output_{};
  std::uint8_t output_head_ = 0;
  std::uint8_t output_tail_ = 0;
  std::array<std::uint8_t, 8> command_{};
  std::uint8_t command_length_ = 0;
  std::uint8_t skip_ = 0; // bytes of a program that it can't take
  bool paused_ = false;
  int starting_ = 0; // milliseconds to the end of its self-test

  Mouse mouse_ = Mouse::Relative;
  Stick stick_ = Stick::Events;
  Port port_ = Port::Mouse;
  bool mouse_off_ = false;
  bool stick_off_ = false;
  bool bottom_up_ = false;
  std::uint8_t button_action_ = 0;
  std::array<std::uint8_t, 2> threshold_{1, 1};
  std::array<std::uint8_t, 2> scale_{1, 1};
  std::array<std::uint8_t, 2> key_step_{1, 1};
  std::array<int, 2> limit_{};
  std::array<int, 2> place_{}; // absolute
  std::array<int, 2> moved_{}; // not yet reported
  std::uint8_t since_asked_ = 0;
  std::array<bool, 2> buttons_{}; // left and right, as last reported
  std::array<std::uint8_t, 2> joystick_{};
  std::array<std::uint8_t, 2> reported_{}; // the joysticks, in events
  std::array<int, 2> way_{};               // the mouse's last step
  std::array<std::uint8_t, 6> repeat_{};   // joystick 0 as cursor keys: RX RY TX TY VX VY, tenths of a second
  std::array<int, 2> held_{};
  std::array<int, 2> stroke_{}; // when the next is due
  int monitor_ = 0;
  int monitor_left_ = 0;
  std::array<bool, 128> keys_{};
  std::array<std::uint8_t, 6> clock_{}; // year, month, day, hour, minute, second
  int millisecond_ = 0;
};

} // namespace vitrine::cores::atarist

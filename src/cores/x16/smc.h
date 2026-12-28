// SPDX-License-Identifier: BSD-2-Clause AND GPL-3.0-or-later
// Copyright (c) 2021 Michael Steil
// Derived from: the Commander X16 emulator (github.com/X16Community/x16-emulator) @ 15ebcbbf45,
//               src/smc.c, src/i2c.c, src/keyboard.c
//               and src/mouse.c, 2-clause BSD
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::cores::x16 {

// The System Management Controller: an ATtiny861 that has the power supply, the buttons, the keyboard and the mouse.
// The 65C02 reaches it over I2C. It is modelled by what its program answers, not by running it.
class Smc {
public:
  static constexpr std::uint8_t kAddress = 0x42;

  // What the 65C02 has asked for, for the machine to do.
  enum class Request : std::uint8_t { kNone, kPowerOff, kPowerCycle, kReset, kNmi };

  // After a reset of the machine: whatever waits is gone.
  void flush();
  void power_on();

  void start(bool reading);
  void write(std::uint8_t value);
  [[nodiscard]] std::uint8_t read();

  // A key's number (IBM's, 1 to 126) goes down or up.
  void key(std::uint8_t number, bool down);
  // The mouse since the last time, y downwards, and its buttons: bit 0 left, 1 right, 2 the middle one.
  void mouse(int x, int y, std::uint8_t buttons);

  // Asked for by keys, as by the 65C02.
  void ask(Request request) { request_ = request; }
  [[nodiscard]] Request take_request();
  // The activity light on the front, which the KERNAL has on while the card is used.
  [[nodiscard]] bool light() const { return light_; }
  // Whether the keyboard has been asked for since the last call.
  [[nodiscard]] bool take_polled();

  void sync_state(emu::StateArchive& archive);

private:
  // Bytes on their way to the 65C02. Of the sixteen places one stays free.
  struct Queue {
    static constexpr int kSize = 16;
    std::array<std::uint8_t, kSize> bytes{};
    int first = 0;
    int count = 0;

    void add(std::uint8_t value);
    [[nodiscard]] std::uint8_t take(); // 0 when there is nothing
  };

  void command(std::uint8_t value);
  [[nodiscard]] std::uint8_t mouse_byte();
  [[nodiscard]] int packet_size() const { return mouse_id_ == 3 ? 4 : 3; }

  Queue keys_;
  Queue mouse_;
  int mouse_x_ = 0; // moved, and not yet told
  int mouse_y_ = 0;
  std::uint8_t mouse_buttons_ = 0;
  std::uint8_t buttons_told_ = 0;
  std::uint8_t mouse_id_ = 0;
  int packet_at_ = 0; // of the packet being read

  std::uint8_t offset_ = 0;
  std::uint8_t default_offset_ = 0;
  int written_ = 0;
  bool key_told_ = false; // of the key and the packet that offset $43 gives
  bool light_ = false;
  bool polled_ = false;
  Request request_ = Request::kNone;
};

} // namespace vitrine::cores::x16

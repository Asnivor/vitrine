// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/devices/bus/epson_qx/keyboard/keyboard.cpp, matrix.cpp (BSD-3-Clause, copyright-holders Carl,
//               Brian Johnson)

#pragma once

#include "devices/cpu/mcs48/mcs48.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::qx10 {

// The matrix of the HASCI keyboard ("Human Applications Standard Computer Interface"), which Rising Star Industries
// designed for Valdocs: kMatrix[row][bit]; a key raises its bit.
inline constexpr std::size_t kRows = 16;
inline constexpr std::array<std::array<const char*, 8>, kRows> kMatrix = {{
    {nullptr, nullptr, "Key Right Shift", "Key Left Shift", nullptr, "Key Right Ctrl", "Key Grph Shift",
     "Key Left Ctrl"},
    {"Key Undo", nullptr, nullptr, nullptr, "Key Tab Rel", "Key Q", "Key 2", "Key Copy Disk"},
    {nullptr, nullptr, nullptr, "Key Space", "Key Shift Lock", "Key W", "Key 3", "Key Help"},
    {"Key Store", nullptr, nullptr, "Key Z", "Key A", "Key E", "Key 4", "Key Stop"},
    {"Key Retrieve", nullptr, nullptr, "Key X", "Key S", "Key R", "Key 5", "Key Mar Sel"},
    {"Key Print", "Key Pad Enter", "Key Pad 3", "Key C", "Key D", "Key T", "Key 6", "Key Caret"},
    {"Key Index", "Key Pad Period", "Key Pad 2", "Key V", "Key F", "Key Y", "Key 7", "Key 1"},
    {"Key Mail", "Key Pad 0", "Key Pad 1", "Key B", "Key G", "Key U", "Key 8", "Key Tab"},
    {nullptr, "Key Pad Equals", "Key Pad Plus", "Key N", "Key H", "Key I", "Key 9", "Key Tab Set"},
    {"Key Menu", "Key Pad 6", "Key Pad 9", "Key M", "Key J", "Key O", "Key 0", nullptr},
    {"Key Calc", "Key Pad 5", "Key Pad 8", "Key Comma", "Key K", "Key P", "Key Minus", nullptr},
    {"Key Sched", "Key Pad 4", "Key Pad 7", "Key Period", "Key L", "Key Half", "Key Equals", nullptr},
    {"Key Draw", nullptr, "Key Pad Minus", "Key Up", "Key Semicolon", "Key Less Than", "Key Backslash", nullptr},
    {nullptr, nullptr, "Key Pad Multiply", "Key Left", "Key Apostrophe", "Key Greater Than", "Key Backspace",
     nullptr},
    {"Key Bold", "Key Style", "Key Pad Divide", "Key Right", "Key Return", "Key Insert", "Key Delete", nullptr},
    {"Key Italic", "Key Size", "Key Dec Tab", "Key Down", "Key Slash", "Key Word", "Key Line", nullptr},
}};

// The keyboard as it looks, for the on-screen keyboard.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

// The keyboard: an Intel 8049 at 11 MHz with its own ROM, on a serial line each way whose clock, of 1200 Hz, the
// computer sends with them. Characters have 8 bits and even parity.
class HasciKeyboard {
public:
  static constexpr std::size_t kRomSize = 2048;

  explicit HasciKeyboard(std::vector<std::uint8_t> rom);

  void reset();
  void set_keys(const std::array<std::uint8_t, kRows>& matrix) { matrix_ = matrix; }
  // A character that the computer has sent.
  void receive(std::uint8_t character);
  // The clock's level from `time` (the CPU's cycles) on: a character, when its last bit has come from the keyboard.
  std::optional<std::uint8_t> set_clock(bool level, std::int64_t time);
  [[nodiscard]] std::uint8_t lights() const { return port2_; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Wiring {
    HasciKeyboard* keyboard;
    std::uint8_t port_in(int /*port*/) { return 0xFF; }
    void port_out(int port, std::uint8_t value);
    std::uint8_t bus_in() { return keyboard->matrix_[keyboard->port1_ & 0x0FU]; }
    void bus_out(std::uint8_t /*value*/) {}
    bool t0() { return !keyboard->clock_; }
    bool t1() { return keyboard->input_; }
    bool irq() { return false; }
  };

  void run_to(std::int64_t time);
  void send_bit();
  std::optional<std::uint8_t> take_bit(bool level);

  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, kRows> matrix_{};
  std::int64_t time_ = 0; // in the CPU's cycles times kScale
  std::uint8_t port1_ = 0xFF;
  std::uint8_t port2_ = 0;
  bool clock_ = false;

  // from the keyboard
  int bits_taken_ = 0; // of the frame, the start bit included
  std::uint16_t output_shift_ = 0;
  // to the keyboard
  bool input_ = true;
  std::uint16_t input_shift_ = 0;
  int bits_to_send_ = 0;
  std::uint8_t waiting_ = 0; // a character that came before the last had gone
  bool is_waiting_ = false;

  devices::Mcs48<Wiring> cpu_;
};

} // namespace vitrine::cores::qx10

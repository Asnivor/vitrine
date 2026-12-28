// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/bus/keytronic/kay_kbd.cpp (BSD-3-Clause, copyright-holders Vas Crabb)

#pragma once

#include "devices/cpu/mcs48/mcs48.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::kaypro {

// The keyboard's matrix: kMatrix[row][bit]; a key pulls its bit low.
inline constexpr std::size_t kRows = 11;
inline constexpr std::array<std::array<const char*, 8>, kRows> kMatrix = {{
    {"Key Pad 0", "Key 4", "Key H", "Key V", "Key Pad 3", "Key Pad 6", "Key Pad 9", nullptr},
    {nullptr, "Key 5", "Key R", "Key B", "Key Pad 2", "Key Pad 5", "Key Pad 8", nullptr},
    {nullptr, "Key 6", "Key T", "Key N", "Key Pad 1", "Key Pad 4", "Key Pad 7", nullptr},
    {"Key Line Feed", "Key 7", "Key Y", "Key M", "Key Backslash", "Key Del", nullptr, nullptr},
    {nullptr, "Key 8", "Key U", "Key Comma", "Key Return", nullptr, "Key Backspace", "Key Right"},
    {"Key Z", "Key W", "Key K", "Key S", "Key Apostrophe", "Key Right Bracket", "Key Grave", "Key Left"},
    {"Key Space", "Key 9", "Key I", "Key Period", "Key L", "Key P", "Key Minus", "Key Up"},
    {nullptr, "Key 0", "Key O", "Key Slash", "Key Semicolon", "Key Left Bracket", "Key Equals", "Key Down"},
    {nullptr, "Key 2", "Key F", "Key X", "Key A", "Key Q", "Key 1", nullptr},
    {nullptr, "Key E", "Key J", "Key D", nullptr, "Key Tab", "Key Esc", nullptr},
    {"Key Pad Period", "Key 3", "Key G", "Key C", "Key Pad Enter", "Key Pad Comma", "Key Pad Minus", nullptr},
}};
// The keys with lines of their own: port 2, bits 0 to 2.
inline constexpr std::array<const char*, 3> kModifiers = {"Key Ctrl", "Key Caps Lock", "Key Shift"};

// The keyboard as it looks, for the on-screen keyboard. The Kaypro II's pad is blue.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows(bool blue_pad);

// The keyboard: an Intel 8049 at 6 MHz with its own ROM, on a serial line of 300 baud each way. It scans the keys,
// sends a character for each, and clicks and beeps through a loudspeaker of its own.
class SerialKeyboard {
public:
  static constexpr std::size_t kRomSize = 2048;

  // What the keyboard does to the machine.
  struct Listener {
    virtual void keyboard_sent(std::uint8_t character) = 0;
    virtual void keyboard_speaker(bool level, std::int64_t time) = 0;

  protected:
    ~Listener() = default;
  };

  SerialKeyboard(std::vector<std::uint8_t> rom, std::int64_t cpu_hz, Listener& listener);

  void reset();
  void set_keys(const std::array<std::uint8_t, kRows>& matrix, std::uint8_t modifiers);
  // A character from the machine has begun to arrive.
  void receive(std::uint8_t character);
  // Up to `time`, in the machine's cycles.
  void run_to(std::int64_t time);
  [[nodiscard]] bool caps_lock_lit() const { return (bus_ & 0x10) != 0; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Wiring {
    SerialKeyboard* keyboard;
    std::uint8_t port_in(int port);
    void port_out(int port, std::uint8_t value);
    std::uint8_t bus_in() { return keyboard->bus_; }
    void bus_out(std::uint8_t value) { keyboard->bus_ = value; }
    bool t0() { return true; }
    bool t1() { return keyboard->input_line(); }
    bool irq() { return false; }
  };

  [[nodiscard]] bool input_line() const;
  void sample_output();

  std::vector<std::uint8_t> rom_;
  Listener& listener_;
  std::int64_t cycle_length_; // of a machine cycle, in the machine's cycles times kScale
  std::int64_t time_ = 0;     // times kScale
  std::int64_t cycles_ = 0;   // machine cycles

  std::array<std::uint8_t, kRows> matrix_{};
  std::uint8_t modifiers_ = 0xFF;
  std::uint8_t bus_ = 0;
  std::uint8_t port2_ = 0xFF;

  // the line to the machine, as the machine's SIO samples it
  std::int64_t next_sample_ = 0;
  int bits_left_ = 0;
  std::uint8_t output_shift_ = 0;
  // the line from the machine
  std::uint16_t input_shift_ = 0xFFFF;
  std::int64_t input_start_ = 0;
  bool input_active_ = false;
  std::uint8_t waiting_ = 0; // a character that came before the last had gone in
  bool is_waiting_ = false;

  devices::Mcs48<Wiring> cpu_;
};

} // namespace vitrine::cores::kaypro

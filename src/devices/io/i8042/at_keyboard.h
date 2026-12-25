// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// IBM's keyboards for the PC AT and PS/2: the keys, the scan codes and the commands, as the system sees them. Written
// from IBM's Technical References.
//
// A key has the number of its scan code in set 2, with E000h added for the keys that send E0h first: 1Ch is A, 5Ah
// Enter and E05Ah the keypad's Enter. Print Screen is E07Ch and Pause E177h, which are special cases inside.
//
// The link to the controller is as bytes with a time, not as bits.
class AtKeyboard {
public:
  enum class Model : std::uint8_t {
    kAt,       // 84 keys: scan code set 2 only, and no answer to "read ID"
    kEnhanced, // 101 or 102 keys, all three sets
  };
  static constexpr std::uint16_t kPrintScreen = 0xE07C;
  static constexpr std::uint16_t kPause = 0xE177;

  explicit AtKeyboard(Model model = Model::kEnhanced) : model_(model) { power_on(); }

  // The self-test takes a third of a second, after which the keyboard sends AAh.
  void power_on();

  void key(std::uint16_t code, bool pressed);

  void advance(int microseconds);

  // The next byte to the system, if there is one. The controller takes it when it can.
  [[nodiscard]] bool has_byte() const { return count_ > 0; }
  std::uint8_t take_byte();
  // A byte from the system.
  void receive(std::uint8_t value);

  [[nodiscard]] bool self_testing() const { return self_test_ > 0; }
  // Caps Lock, Num Lock and Scroll Lock in bits 2, 1 and 0.
  [[nodiscard]] int leds() const { return leds_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kSelfTestMicroseconds = 350'000;
  static constexpr int kBufferSize = 16;

  void set_defaults();
  void put(std::uint8_t value);
  void answer(std::uint8_t value); // ahead of what the keys have sent
  void send_key(std::uint16_t code, bool pressed, bool repeated);
  void send_code(std::uint16_t code, bool pressed);
  [[nodiscard]] bool is_down(std::uint16_t code) const;
  void mark(std::uint16_t code, bool down);
  [[nodiscard]] bool shifted() const { return is_down(0x12) || is_down(0x59); }

  Model model_;
  std::array<std::uint8_t, 24> buffer_{}; // the keys' 16 bytes and a command's answers
  int count_ = 0;
  std::array<std::uint64_t, 4> down_{}; // the keys that are down: 128 plain ones, then the E0h ones
  std::uint8_t command_ = 0;            // one that waits for its parameter
  std::uint8_t last_sent_ = 0;
  int scan_set_ = 2;
  int leds_ = 0;
  bool enabled_ = true;
  int self_test_ = 0;           // microseconds to its end
  std::uint16_t repeating_ = 0; // the key that typematic repeats
  int repeat_time_ = 0;
  int repeat_delay_ = 500'000;
  int repeat_period_ = 91'743;
};

} // namespace vitrine::devices

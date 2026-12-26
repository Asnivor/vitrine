// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <bitset>
#include <cstdint>

namespace vitrine::devices {

// Digital's LK201 keyboard, of the VT220, the Rainbow and later machines, as its technical manual describes it: a code
// of a byte for each key, sent at 4800 baud, and commands that come the other way. Its 14 divisions of keys each work
// in one of three ways: they send a code when pressed, the same and then a "metronome" while held, or one when pressed
// and another when released.
class Lk201 {
public:
  static constexpr int kBitsPerSecond = 4800;
  static constexpr int kBellHz = 2000;
  using Keys = std::bitset<256>; // by their codes

  // The keyboard gets its power: it tests itself and says so.
  void power_on();
  void set_keys(const Keys& down) { down_ = down; }

  // Time passes, a bit of the serial line at a time.
  void clock();
  // A byte from the machine.
  void receive(std::uint8_t value);
  // A byte that has just been sent, or -1.
  int take_sent();
  // It looked at its keys since this was last called.
  bool take_scanned();

  // The lamps: 1 Wait, 2 Compose, 4 Lock, 8 Hold Screen.
  [[nodiscard]] int lamps() const { return lamps_; }
  // How loud its sounder is now, 0 to 8.
  [[nodiscard]] int loudness() const { return sound_bits_ > 0 ? loudness_ : 0; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Mode : std::uint8_t { kDown, kRepeat, kDownUp };
  static constexpr int kDivisions = 14;
  static constexpr int kQueue = 4;

  void set_defaults();
  [[nodiscard]] static int division(int code);
  [[nodiscard]] Mode mode(int code) const { return modes_[static_cast<std::size_t>(division(code))]; }
  void scan();
  void press(int code);
  void release(int code);
  void repeat();
  void hold(int code);
  void send(int code);
  void click(int code);
  void sound(int bits, int volume);
  void set_mode(std::uint8_t command);
  void peripheral(std::uint8_t command);

  Keys down_;
  Keys seen_; // as they were at the last scan
  std::array<Mode, kDivisions + 1> modes_{};
  std::array<std::uint8_t, kDivisions + 1> buffers_{}; // which rate each repeats at
  std::array<std::uint8_t, 4> timeouts_{};             // in 5 ms
  std::array<std::uint8_t, 4> intervals_{};            // codes a second
  int repeating_ = 0;                                  // the key, or 0
  int repeat_bits_ = 0;                                // until its next metronome
  bool repeat_silenced_ = false;                       // until another key
  bool repeat_on_ = true;
  bool resend_ = false; // another code came between: the key's own goes again before its metronomes

  std::array<std::uint8_t, kQueue> queue_{};
  int queued_ = 0;
  int sending_ = -1;
  int bits_left_ = 0;
  int sent_ = -1;
  bool locked_ = false;
  bool lost_ = false; // keys, while it was locked

  int command_ = -1; // that has parameters to come
  int first_parameter_ = -1;
  int lamps_ = 0;
  int click_volume_ = 0;
  int bell_volume_ = 0;
  bool clicks_ = true;
  bool control_clicks_ = false;
  int sound_bits_ = 0;
  int loudness_ = 0;
  int scan_bits_ = 0;
  int test_bits_ = 0; // left of the test at power-on
  bool scanned_ = false;
};

} // namespace vitrine::devices

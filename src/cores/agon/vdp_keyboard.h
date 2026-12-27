// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2019-2022 Fabrizio Di Vittorio, for the conversion and the layouts
//
// Derived from: vdp-gl (the Agon's fork of FabGL 1.0.8) src/devdrivers/keyboard.cpp, src/fabutils.cpp
//               (virtualKeyToASCII); agon-vdp v2.16.0 video/agon_ps2.h

#pragma once

#include "cores/agon/vdp_layouts.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::agon {

// The PS/2 keyboard and the drawing library's conversion of its scan codes (set 2) into characters.
class Keyboard {
public:
  struct Event {
    std::uint16_t key = 0; // a VirtualKey
    std::uint8_t character = 0;
    bool down = false;
    std::uint8_t modifiers = 0; // Ctrl, Shift, left Alt, right Alt, Caps Lock, Num Lock, Scroll Lock, GUI

    void sync_state(emu::StateArchive& ar);
  };

  void reset();
  // A key goes down or up. The keyboard itself repeats the last one that went down.
  void set_key(std::uint8_t scan_code, bool extended, bool down);
  void run(std::uint32_t milliseconds);

  [[nodiscard]] bool take(Event& event);
  void inject(std::uint16_t key, bool down); // as if it came from the keyboard
  [[nodiscard]] bool is_down(std::uint16_t key) const { return key < down_.size() && down_[key] != 0; }
  [[nodiscard]] bool shift_down() const { return is_down(vk::LShift) || is_down(vk::RShift); }
  [[nodiscard]] bool control_down() const { return is_down(vk::LCtrl) || is_down(vk::RCtrl); }
  [[nodiscard]] static int character_of(std::uint16_t key, std::uint8_t modifiers); // -1: none

  void set_layout(std::uint8_t region); // the numbers of VDU 23,0,&81; an unknown one is the British
  [[nodiscard]] std::uint8_t layout() const { return layout_; }
  void set_repeat(std::uint16_t delay, std::uint16_t rate); // values out of range leave it as it is
  [[nodiscard]] std::uint16_t repeat_delay() const { return delay_; }
  [[nodiscard]] std::uint16_t repeat_rate() const { return rate_; }
  void set_leds(std::uint8_t leds) { leds_ = leds & 7; } // Scroll Lock, Caps Lock, Num Lock
  [[nodiscard]] std::uint8_t leds() const { return leds_; }

  void sync_state(emu::StateArchive& ar);

private:
  static constexpr std::uint8_t kControl = 0x01;
  static constexpr std::uint8_t kShift = 0x02;
  static constexpr std::uint8_t kLeftAlt = 0x04;
  static constexpr std::uint8_t kRightAlt = 0x08;
  static constexpr std::uint8_t kCapsLock = 0x10;
  static constexpr std::uint8_t kNumLock = 0x20;
  static constexpr std::uint8_t kScrollLock = 0x40;
  static constexpr std::uint8_t kGui = 0x80;

  void convert(std::uint8_t scan_code, bool extended, bool down);
  [[nodiscard]] std::uint16_t key_of(std::uint8_t scan_code, bool extended) const;
  [[nodiscard]] std::uint16_t alternate(std::uint16_t key, bool down) const;
  void post(const Event& event);
  void set_modifier(std::uint8_t bit, bool on) {
    modifiers_ = static_cast<std::uint8_t>(on ? modifiers_ | bit : modifiers_ & ~bit);
  }
  void toggle_lock(std::uint8_t bit);

  std::array<std::uint8_t, vk::Last> down_{};
  std::vector<Event> queue_;
  std::uint8_t modifiers_ = 0;
  std::uint8_t layout_ = 0;
  std::uint8_t leds_ = 0;
  std::uint16_t dead_key_ = 0;
  std::uint8_t typed_number_ = 0; // Alt and the keypad's digits
  std::uint16_t delay_ = 500;
  std::uint16_t rate_ = 100;
  std::uint8_t held_ = 0; // the scan code that repeats, 0 for none
  bool held_extended_ = false;
  std::uint32_t until_repeat_ = 0;
};

} // namespace vitrine::agon

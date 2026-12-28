// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023 Paul Scott Robson and the other authors of the Neo6502 firmware (MIT)
//
// Derived from: neo6502-firmware @ a0bc7c9592 core/firmware/common/sources/interface/{keyboard,locale}.cpp
//               and core/firmware/sources/hardware/usbdriver.cpp

#pragma once

#include "cores/neo6502/display.h"
#include "cores/neo6502/memory.h"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

namespace vitrine::neo6502 {

// The USB keyboard and mouse as the firmware sees them. Keys go by their USB codes.
class Input {
public:
  static constexpr int kKeys = 0x65;
  static constexpr int kPads = 2;

  Input(Memory& memory, Display& display) : memory_(memory), display_(display) {}
  void reset();
  void sync_state(emu::StateArchive& s);

  // What the keyboard says is down, at most six keys. True when the keys that restart the board are.
  [[nodiscard]] bool report(std::uint8_t modifiers, std::span<const std::uint8_t> keys, std::uint32_t now);
  void repeat(std::uint32_t now);

  void insert(std::uint8_t character);
  [[nodiscard]] bool waiting() const { return head_ != tail_; }
  [[nodiscard]] std::uint8_t take();
  [[nodiscard]] std::uint8_t key(int code) const { return code < kKeys ? down_[static_cast<std::size_t>(code)] : 0; }
  [[nodiscard]] std::uint8_t modifiers() const { return modifiers_; }
  [[nodiscard]] std::uint8_t as_controller() const;

  [[nodiscard]] std::uint8_t set_hot_key(int number, std::string_view text);
  void list_hot_keys();
  void set_locale(std::uint8_t first, std::uint8_t second);

  struct Mouse {
    bool present = false;
    std::uint8_t buttons = 0;
    std::uint8_t wheel = 0;
  };
  Mouse& mouse() { return mouse_; }
  void move_mouse(int x, int y);

  struct Pads {
    int count = 0;
    std::array<std::uint8_t, kPads> buttons{};
  };
  Pads& pads() { return pads_; }

private:
  static constexpr int kQueue = 64;
  static constexpr int kHotKeys = 10;
  static constexpr int kHotKeyText = 48;

  void event(bool down, int code, std::uint8_t modifiers, std::uint32_t now);
  [[nodiscard]] std::uint8_t character(int code, std::uint8_t modifiers);

  Memory& memory_;
  Display& display_;
  std::array<std::uint8_t, kKeys> down_{};
  std::array<std::uint8_t, kKeys> reported_{};
  std::uint8_t modifiers_ = 0;
  std::array<std::uint8_t, kQueue> queue_{};
  std::uint8_t head_ = 0;
  std::uint8_t tail_ = 0;
  std::uint8_t repeating_ = 0;
  std::uint8_t repeating_key_ = 0;
  std::uint32_t next_repeat_ = 0;
  std::array<std::array<char, kHotKeyText + 1>, kHotKeys> hot_keys_{};
  std::int32_t locale_ = 0; // where its keys start in the table; 0: none
  Mouse mouse_;
  Pads pads_;
};

} // namespace vitrine::neo6502

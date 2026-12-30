// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023 Paul Scott Robson and the other authors of the Neo6502 firmware (MIT)
//
// Derived from: neo6502-firmware @ a0bc7c9592 core/firmware/common/sources/interface/{keyboard,locale,mouse}.cpp
//               and core/firmware/sources/hardware/usbdriver.cpp

#include "cores/neo6502/input.h"

#include "cores/neo6502/data_tables.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <string>

namespace vitrine::neo6502 {

namespace {

constexpr std::uint8_t kPressed = 0xFF;
constexpr std::uint8_t kControlKeys = 0x11;
constexpr std::uint8_t kShiftKeys = 0x22;
constexpr std::uint8_t kRestartKeys = 0x45; // left Ctrl and Alt with AltGr

constexpr int kKeyA = 0x04;
constexpr int kKey1 = 0x1E;
constexpr int kKeyEscape = 0x29;
constexpr int kKeyF1 = 0x3A;
constexpr int kKeypad1 = 0x59;

constexpr std::uint32_t kFirstRepeat = 90;
constexpr std::uint32_t kNextRepeat = 12;

struct Key {
  std::uint8_t code;
  std::uint8_t plain;
  std::uint8_t shifted;
};
constexpr std::array<Key, 28> kOtherKeys = {{
    {0x2D, '-', '_'},         {0x2E, '=', '+'},
    {0x2F, '[', '{'},         {0x30, ']', '}'},
    {0x31, '\\', '|'},        {0x32, '#', '~'},
    {0x33, ';', ':'},         {0x34, '\'', '"'},
    {0x35, '`', '~'},         {0x36, ',', '<'},
    {0x37, '.', '>'},         {0x38, '/', '?'},
    {0x2C, ' ', ' '},         {0x64, '\\', '|'},
    {0x50, kLeft, kLeft},     {0x4F, kRight, kRight},
    {0x49, kInsert, kInsert}, {0x4E, kPageDown, kPageDown},
    {0x4D, kEnd, kEnd},       {0x4C, kDelete, kDelete},
    {0x2B, kTab, kTab},       {0x28, kEnter, kEnter},
    {0x4B, kPageUp, kPageUp}, {0x51, kDown, kDown},
    {0x4A, kHome, kHome},     {0x52, kUp, kUp},
    {0x29, kEscape, kEscape}, {0x2A, kBackspace, kBackspace},
}};

std::uint8_t lower(std::uint8_t letter) {
  return letter >= 'A' && letter <= 'Z' ? static_cast<std::uint8_t>(letter + 0x20) : letter;
}

} // namespace

void Input::reset() {
  down_.fill(0);
  reported_.fill(0);
  modifiers_ = 0;
  head_ = tail_ = 0;
  repeating_ = 0;
  repeating_key_ = 0;
  mouse_.buttons = 0;
  mouse_.wheel = 0;
}

void Input::sync_state(emu::StateArchive& s) {
  s.section("input", 1, [&] {
    s.sync_array("down", std::span(down_));
    s.sync_array("reported", std::span(reported_));
    s.sync("modifiers", modifiers_);
    s.sync_array("queue", std::span(queue_));
    s.sync("head", head_);
    s.sync("tail", tail_);
    s.sync("repeating", repeating_);
    s.sync("repeating_key", repeating_key_);
    s.sync("next_repeat", next_repeat_);
    for (auto& text : hot_keys_) {
      s.sync_array("hot_key", std::span(text));
    }
    s.sync("locale", locale_);
    s.sync("mouse_buttons", mouse_.buttons);
    s.sync("mouse_wheel", mouse_.wheel);
    s.sync_array("pads", std::span(pads_.buttons));
  });
}

bool Input::report(std::uint8_t modifiers, std::span<const std::uint8_t> keys, std::uint32_t now) {
  std::array<std::uint8_t, kKeys> current{};
  bool restart = false;
  for (int code : keys) {
    if (code >= kKeypad1 && code < kKeypad1 + 10) {
      code = code - kKeypad1 + kKey1;
    }
    restart = restart || (modifiers & kRestartKeys) == kRestartKeys;
    if (code != 0 && code < kKeys) {
      if (reported_[static_cast<std::size_t>(code)] == 0) {
        event(true, code, modifiers, now);
      }
      current[static_cast<std::size_t>(code)] = 1;
      reported_[static_cast<std::size_t>(code)] = 1;
    }
  }
  for (int code = 0; code < kKeys; ++code) {
    if (reported_[static_cast<std::size_t>(code)] != 0 && current[static_cast<std::size_t>(code)] == 0) {
      event(false, code, 0, now);
    }
  }
  reported_ = current;
  return restart;
}

void Input::event(bool down, int code, std::uint8_t modifiers, std::uint32_t now) {
  if (down && code == kKeyEscape) {
    memory_.ram[kControlPort + 3] |= 0x80;
  }
  if (!down) {
    down_[static_cast<std::size_t>(code)] = 0;
    modifiers_ = 0;
    if (code == repeating_key_) {
      repeating_ = 0;
    }
    return;
  }
  down_[static_cast<std::size_t>(code)] = kPressed;
  modifiers_ = modifiers;
  if (const std::uint8_t typed = character(code, modifiers); typed != 0) {
    repeating_ = typed;
    repeating_key_ = static_cast<std::uint8_t>(code);
    insert(typed);
    next_repeat_ = now + kFirstRepeat;
  }
}

void Input::repeat(std::uint32_t now) {
  if (repeating_ != 0 && now >= next_repeat_) {
    insert(repeating_);
    next_repeat_ = now + kNextRepeat;
  }
}

void Input::insert(std::uint8_t character) {
  const auto next = static_cast<std::uint8_t>((tail_ + 1) % kQueue);
  if (next != head_) {
    queue_[tail_] = character;
    tail_ = next;
  }
}

std::uint8_t Input::take() {
  if (head_ == tail_) {
    return 0;
  }
  const std::uint8_t typed = queue_[head_];
  head_ = static_cast<std::uint8_t>((head_ + 1) % kQueue);
  return typed;
}

std::uint8_t Input::character(int code, std::uint8_t modifiers) {
  std::uint8_t typed = 0;
  if (code >= kKeyF1 && code < kKeyF1 + kHotKeys) {
    for (const char letter : hot_keys_[static_cast<std::size_t>(code - kKeyF1)]) {
      if (letter == '\0') {
        break;
      }
      insert(static_cast<std::uint8_t>(letter));
    }
  }
  if (code >= kKeyA && code < kKeyA + 26) {
    typed = static_cast<std::uint8_t>(code - kKeyA + ((modifiers & kShiftKeys) != 0 ? 'A' : 'a'));
    if ((modifiers & kControlKeys) != 0) {
      typed &= 0x1F;
    }
  } else if (code >= kKey1 && code < kKey1 + 10) {
    const int digit = (code - kKey1 + 1) % 10;
    typed = static_cast<std::uint8_t>((modifiers & kShiftKeys) != 0 ? ")!@#$%^&*("[digit] : '0' + digit);
  } else if (const auto key = std::ranges::find(kOtherKeys, code, &Key::code); key != kOtherKeys.end()) {
    typed = modifiers != 0 ? key->shifted : key->plain; // any of them counts as Shift
  }
  if (locale_ != 0) {
    for (auto at = static_cast<std::size_t>(locale_); kLocales[at] != 0xFF; at += 3) {
      const std::uint8_t wanted = kLocales[at];
      if ((wanted == 0 ? modifiers == 0 : (modifiers & wanted) != 0) && kLocales[at + 1] == code) {
        typed = kLocales[at + 2];
      }
    }
  }
  return typed;
}

void Input::set_locale(std::uint8_t first, std::uint8_t second) {
  first = lower(first);
  second = lower(second);
  locale_ = 0;
  for (std::size_t at = 0; kLocales[at] != 0; at += kLocales[at]) {
    if (kLocales[at + 1] == first && kLocales[at + 2] == second) {
      locale_ = static_cast<std::int32_t>(at + 3);
      display_.print("Locale is now '");
      display_.write(first);
      display_.write(second);
      display_.print("'\r");
    }
  }
  if (locale_ == 0) {
    display_.print("Setting the locale failed.\r");
  }
}

std::uint8_t Input::set_hot_key(int number, std::string_view text) {
  if (text.size() > kHotKeyText || number < 1 || number > kHotKeys) {
    return 1;
  }
  auto& key = hot_keys_[static_cast<std::size_t>(number - 1)];
  key.fill('\0');
  std::ranges::copy(text, key.begin());
  return 0;
}

void Input::list_hot_keys() {
  for (int number = 1; number <= kHotKeys; ++number) {
    const std::string_view text(hot_keys_[static_cast<std::size_t>(number - 1)].data());
    if (text.empty()) {
      continue;
    }
    display_.write('F');
    display_.print(std::to_string(number));
    display_.print(number < 10 ? "  : \"" : " : \"");
    for (const char letter : text) {
      if (letter == kEnter) {
        display_.print("<Enter>");
      } else {
        display_.write(static_cast<std::uint8_t>(letter));
      }
    }
    display_.print("\"\r");
  }
}

std::uint8_t Input::as_controller() const {
  // For left, right, up, down, A, B, X and Y: the letter of the left hand's set or O, P, K and L, then the other's.
  static constexpr std::array<std::array<std::uint8_t, 2>, 8> kButtons = {
      {{4, 80}, {7, 79}, {26, 82}, {22, 81}, {18, 29}, {19, 27}, {14, 6}, {15, 25}}};
  unsigned held = 0;
  for (std::size_t button = 0; button < kButtons.size(); ++button) {
    if ((down_[kButtons[button][0]] | down_[kButtons[button][1]]) != 0) {
      held |= 1u << button;
    }
  }
  return static_cast<std::uint8_t>(held);
}

void Input::move_mouse(int x, int y) {
  Display::Pointer& pointer = display_.pointer();
  pointer.x = static_cast<std::uint16_t>(std::clamp(pointer.x + x, 0, kWidth));
  pointer.y = static_cast<std::uint16_t>(std::clamp(pointer.y + y, 0, kHeight));
}

} // namespace vitrine::neo6502

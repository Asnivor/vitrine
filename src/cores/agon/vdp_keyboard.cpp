// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2019-2022 Fabrizio Di Vittorio, for the conversion
//
// Derived from: vdp-gl (the Agon's fork of FabGL 1.0.8) src/devdrivers/keyboard.cpp, src/codepages.cpp

#include "cores/agon/vdp_keyboard.h"

#include <algorithm>

namespace vitrine::agon {

namespace {

constexpr std::size_t kQueueLength = 32; // the library's
constexpr std::uint8_t kPauseCode = 0xE1;

std::uint16_t with_num_lock(std::uint16_t key) {
  switch (key) {
  case vk::KpDelete:
    return vk::KpPeriod;
  case vk::KpInsert:
    return vk::Kp0;
  case vk::KpEnd:
    return vk::Kp1;
  case vk::KpDown:
    return vk::Kp2;
  case vk::KpPagedown:
    return vk::Kp3;
  case vk::KpLeft:
    return vk::Kp4;
  case vk::KpCenter:
    return vk::Kp5;
  case vk::KpRight:
    return vk::Kp6;
  case vk::KpHome:
    return vk::Kp7;
  case vk::KpUp:
    return vk::Kp8;
  case vk::KpPageup:
    return vk::Kp9;
  default:
    return key;
  }
}

int keypad_digit(std::uint16_t key) {
  switch (key) {
  case vk::KpInsert:
    return 0;
  case vk::KpEnd:
    return 1;
  case vk::KpDown:
    return 2;
  case vk::KpPagedown:
    return 3;
  case vk::KpLeft:
    return 4;
  case vk::KpCenter:
    return 5;
  case vk::KpRight:
    return 6;
  case vk::KpHome:
    return 7;
  case vk::KpUp:
    return 8;
  case vk::KpPageup:
    return 9;
  default:
    return key >= vk::Kp0 && key <= vk::Kp9 ? key - vk::Kp0 : -1;
  }
}

bool is_alt(std::uint16_t key) { return key == vk::LAlt || key == vk::RAlt; }

int with_control(std::uint16_t key) {
  if (key >= vk::SmallA && key <= vk::SmallZ) {
    return key - vk::SmallA + 1;
  }
  if (key >= vk::CapitalA && key <= vk::CapitalZ) {
    return key - vk::CapitalA + 1;
  }
  switch (key) {
  case vk::Space:
  case vk::Digit2:
    return 0x00;
  case vk::Backspace:
  case vk::Delete:
  case vk::KpDelete:
    return 0x7F;
  case vk::Return:
  case vk::KpEnter:
    return 0x0A;
  case vk::Escape:
  case vk::Leftbracket:
    return 0x1B;
  case vk::Backslash:
    return 0x1C;
  case vk::Rightbracket:
    return 0x1D;
  case vk::Digit6:
  case vk::Tilde:
    return 0x1E;
  case vk::Minus:
  case vk::Question:
    return 0x1F;
  default:
    return -1;
  }
}

} // namespace

int Keyboard::character_of(std::uint16_t key, std::uint8_t modifiers) {
  if ((modifiers & kControl) != 0) {
    return with_control(key);
  }
  if (key >= vk::Digit0 && key <= vk::Digit9) {
    return key - vk::Digit0 + '0';
  }
  if (key >= vk::Kp0 && key <= vk::Kp9) {
    return key - vk::Kp0 + '0';
  }
  if (key >= vk::SmallA && key <= vk::SmallZ) {
    return key - vk::SmallA + 'a';
  }
  if (key >= vk::CapitalA && key <= vk::CapitalZ) {
    return key - vk::CapitalA + 'A';
  }
  switch (key) {
  case vk::Backspace:
    return 0x08;
  case vk::Return:
  case vk::KpEnter:
    return 0x0D;
  case vk::Tab:
    return (modifiers & kShift) != 0 ? -1 : 0x09;
  case vk::Escape:
    return 0x1B;
  case vk::Scrolllock:
    return (modifiers & kScrollLock) != 0 ? 0x13 : 0x11;
  case vk::Space:
    return ' ';
  case vk::Quote:
    return '\'';
  case vk::Quotedbl:
    return '"';
  case vk::Equals:
    return '=';
  case vk::Minus:
  case vk::KpMinus:
    return '-';
  case vk::Plus:
  case vk::KpPlus:
    return '+';
  case vk::KpMultiply:
  case vk::Asterisk:
    return '*';
  case vk::KpDivide:
  case vk::Slash:
    return '/';
  case vk::KpPeriod:
  case vk::Period:
    return '.';
  case vk::Colon:
    return ':';
  case vk::Comma:
    return ',';
  case vk::Semicolon:
    return ';';
  case vk::Ampersand:
    return '&';
  case vk::Verticalbar:
    return '|';
  case vk::Hash:
    return '#';
  case vk::At:
    return '@';
  case vk::Caret:
    return '^';
  case vk::Dollar:
    return '$';
  case vk::Graveaccent:
    return '`';
  case vk::Percent:
    return '%';
  case vk::Exclaim:
    return '!';
  case vk::Leftbrace:
    return '{';
  case vk::Rightbrace:
    return '}';
  case vk::Leftparen:
    return '(';
  case vk::Rightparen:
    return ')';
  case vk::Less:
    return '<';
  case vk::Greater:
    return '>';
  case vk::Underscore:
    return '_';
  case vk::Backslash:
    return '\\';
  case vk::Question:
    return '?';
  case vk::Leftbracket:
    return '[';
  case vk::Rightbracket:
    return ']';
  case vk::Tilde:
    return '~';
  default:
    break;
  }
  for (const KeyCharacter& entry : code_page_1252()) {
    if (entry.key == key) {
      return entry.character;
    }
  }
  return -1;
}

void Keyboard::reset() { *this = {}; }

void Keyboard::set_layout(std::uint8_t region) { layout_ = region < keyboard_layouts().size() ? region : 0; }

void Keyboard::set_repeat(std::uint16_t delay, std::uint16_t rate) {
  if (delay >= 250 && delay <= 1000) {
    delay_ = static_cast<std::uint16_t>(delay / 250 * 250);
  }
  if (rate >= 33 && rate <= 500) {
    rate_ = rate;
  }
}

void Keyboard::set_key(std::uint8_t scan_code, bool extended, bool down) {
  if (down) {
    held_ = scan_code == kPauseCode ? std::uint8_t{0} : scan_code; // Pause doesn't repeat
    held_extended_ = extended;
    until_repeat_ = delay_;
  } else if (held_ == scan_code && held_extended_ == extended) {
    held_ = 0;
  }
  if (scan_code != kPauseCode || down) { // which has no code for its release either
    convert(scan_code, extended, down);
  }
}

void Keyboard::run(std::uint32_t milliseconds) {
  if (held_ == 0) {
    return;
  }
  if (until_repeat_ > milliseconds) {
    until_repeat_ -= milliseconds;
    return;
  }
  until_repeat_ = rate_;
  convert(held_, held_extended_, true);
}

std::uint16_t Keyboard::key_of(std::uint8_t scan_code, bool extended) const {
  if (scan_code == kPauseCode) {
    return vk::Pause;
  }
  std::uint16_t key = vk::None;
  for (const KeyboardLayout* layout = keyboard_layouts()[layout_]; layout != nullptr && key == vk::None;
       layout = layout->inherited) {
    for (const ScanKey& entry : extended ? layout->extended : layout->plain) {
      if (entry.scan_code == scan_code) {
        key = entry.key;
        break;
      }
    }
  }
  return (modifiers_ & (kNumLock | kShift)) == kNumLock ? with_num_lock(key) : key;
}

std::uint16_t Keyboard::alternate(std::uint16_t key, bool down) const {
  if (!down && is_down(key)) {
    return key;
  }
  for (const KeyboardLayout* layout = keyboard_layouts()[layout_]; layout != nullptr; layout = layout->inherited) {
    // What it became when it went down, whatever has happened to the other keys since
    for (const AlternateKey& entry : layout->alternates) {
      if (entry.key == key && is_down(entry.becomes)) {
        return entry.becomes;
      }
    }
    for (const AlternateKey& entry : layout->alternates) {
      if (entry.key == key && entry.modifiers == (modifiers_ & (kControl | kShift | kLeftAlt | kRightAlt))) {
        return entry.becomes;
      }
    }
  }
  return key;
}

void Keyboard::toggle_lock(std::uint8_t bit) {
  modifiers_ ^= bit;
  leds_ = static_cast<std::uint8_t>(((modifiers_ & kScrollLock) != 0 ? 1 : 0) |
                                    ((modifiers_ & kCapsLock) != 0 ? 2 : 0) | ((modifiers_ & kNumLock) != 0 ? 4 : 0));
}

void Keyboard::convert(std::uint8_t scan_code, bool extended, bool down) {
  Event event;
  event.down = down;
  event.modifiers = modifiers_;
  std::uint16_t key = key_of(scan_code, extended);
  if (key == vk::None) {
    return;
  }
  if ((modifiers_ & kCapsLock) != 0) {
    if (key >= vk::SmallA && key <= vk::SmallZ) {
      key = static_cast<std::uint16_t>(key - vk::SmallA + vk::CapitalA);
    } else if (key >= vk::CapitalA && key <= vk::CapitalZ) {
      key = static_cast<std::uint16_t>(key - vk::CapitalA + vk::SmallA);
    }
  }
  key = alternate(key, down);
  switch (key) {
  case vk::LCtrl:
  case vk::RCtrl:
    set_modifier(kControl, down);
    break;
  case vk::LAlt:
    set_modifier(kLeftAlt, down);
    break;
  case vk::RAlt:
    set_modifier(kRightAlt, down);
    break;
  case vk::LShift:
  case vk::RShift:
    set_modifier(kShift, down);
    break;
  case vk::LGui:
  case vk::RGui:
    set_modifier(kGui, down);
    break;
  case vk::Capslock:
    if (!down) {
      toggle_lock(kCapsLock);
    }
    break;
  case vk::Numlock:
    if (!down) {
      toggle_lock(kNumLock);
    }
    break;
  case vk::Scrolllock:
    if (!down) {
      toggle_lock(kScrollLock);
    }
    break;
  default:
    break;
  }

  const KeyboardLayout& layout = *keyboard_layouts()[layout_];
  if (std::ranges::find(layout.dead_keys, key) != layout.dead_keys.end()) {
    dead_key_ = key;
    return;
  }
  if (dead_key_ != vk::None) {
    for (const DeadKey& entry : layout.dead_combinations) {
      if (entry.key == key && entry.dead_key == dead_key_) {
        key = entry.becomes;
        break;
      }
    }
    if (!down && key != vk::LShift && key != vk::RShift && key != vk::RAlt) {
      dead_key_ = vk::None;
    }
  }

  event.key = key;
  event.character = static_cast<std::uint8_t>(std::max(character_of(key, event.modifiers), 0));

  // Alt with digits on the keypad makes the character of that number when Alt comes up.
  if (!is_alt(key) && (modifiers_ & kLeftAlt) != 0) {
    if (const int digit = keypad_digit(key); digit >= 0) {
      if (down) {
        typed_number_ = static_cast<std::uint8_t>(typed_number_ * 10 + digit);
      }
      return;
    }
    typed_number_ = 0;
    post(event);
    return;
  }
  post(event);
  if (typed_number_ > 0 && is_alt(key) && !down) {
    event.key = vk::Ascii;
    event.character = typed_number_;
    typed_number_ = 0;
    event.down = true;
    post(event);
    event.down = false;
    post(event);
  }
}

void Keyboard::post(const Event& event) {
  down_[event.key] = event.down ? 1 : 0;
  if (queue_.size() < kQueueLength) {
    queue_.push_back(event);
  }
}

void Keyboard::inject(std::uint16_t key, bool down) {
  if (key >= down_.size()) {
    return;
  }
  post({key, static_cast<std::uint8_t>(std::max(character_of(key, modifiers_), 0)), down, modifiers_});
}

bool Keyboard::take(Event& event) {
  if (queue_.empty()) {
    return false;
  }
  event = queue_.front();
  queue_.erase(queue_.begin());
  return true;
}

void Keyboard::Event::sync_state(emu::StateArchive& ar) {
  ar.sync("key", key);
  ar.sync("character", character);
  ar.sync("down", down);
  ar.sync("modifiers", modifiers);
}

void Keyboard::sync_state(emu::StateArchive& ar) {
  ar.sync_array("down", std::span(down_));
  auto waiting = static_cast<std::uint8_t>(queue_.size());
  ar.sync("waiting", waiting);
  if (ar.is_reading()) {
    queue_.assign(std::min<std::size_t>(waiting, kQueueLength), {});
  }
  for (Event& event : queue_) {
    event.sync_state(ar);
  }
  ar.sync("modifiers", modifiers_);
  ar.sync("layout", layout_);
  if (layout_ >= keyboard_layouts().size()) {
    layout_ = 0;
  }
  ar.sync("leds", leds_);
  ar.sync("dead_key", dead_key_);
  ar.sync("typed_number", typed_number_);
  ar.sync("delay", delay_);
  ar.sync("rate", rate_);
  ar.sync("held", held_);
  ar.sync("held_extended", held_extended_);
  ar.sync("until_repeat", until_repeat_);
}

} // namespace vitrine::agon

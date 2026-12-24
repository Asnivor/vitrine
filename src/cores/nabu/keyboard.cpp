// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The keys' places in the matrix are MAME's (src/mame/misc/nabupc_kbd.cpp, BSD-3-Clause, Brian Johnson); the rows are
// those of the keyboard in photographs.

#include "cores/nabu/keyboard.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::nabu {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kShift = MatrixKey::kShift;

constexpr std::size_t kModifierLine = 8;
constexpr std::uint32_t kCapsContact = 0x02;
constexpr int kBitCycles = 128; // of the 6803 to a bit
constexpr int kAdcCycles = 72;  // the ADC0809's 64 clocks to a conversion, and eight to begin
constexpr int kPaddleCentre = 128;

constexpr MatrixKey gap(float width) {
  MatrixKey key;
  key.width = width;
  return key;
}

const std::vector<MatrixRow>& keyboard_rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key Esc", "ESC", "", "", 0, 1, "Escape", 1.0f, kModifier},
        {"Key 1", "1", "!", "", 3, 1, "1"},
        {"Key 2", "2", "@", "", 2, 1, "2"},
        {"Key 3", "3", "#", "", 3, 4, "3"},
        {"Key 4", "4", "$", "", 2, 4, "4"},
        {"Key 5", "5", "%", "", 3, 5, "5"},
        {"Key 6", "6", "^", "", 2, 5, "6"},
        {"Key 7", "7", "&", "", 3, 0, "7"},
        {"Key 8", "8", "*", "", 2, 0, "8"},
        {"Key 9", "9", "(", "", 3, 6, "9"},
        {"Key 0", "0", ")", "", 2, 6, "0"},
        {"Key -", "-", "_", "", 3, 3, "-"},
        {"Key =", "=", "+", "", 2, 3, "="},
        {"Key Pause", "PAUSE", "", "", 3, 7, "End", 1.0f, kModifier},
        {"Key TV NABU", "TV NABU", "", "", 2, 7, "PageUp", 1.0f, kModifier},
        gap(1.0f),
        {"Key Up", "↑", "", "", 2, 2, "Up", 1.0f, kAccent},
        {"Key Yes", "YES", "", "", 3, 2, "Home", 1.0f, kAccent}},
       0.5f},
      {{{"Key Tab", "TAB", "", "", 4, 1, "Tab", 1.4f, kModifier},
        {"Key Q", "Q", "", "", 1, 1, "Q"},
        {"Key W", "W", "", "", 0, 4, "W"},
        {"Key E", "E", "", "", 1, 4, "E"},
        {"Key R", "R", "", "", 0, 5, "R"},
        {"Key T", "T", "", "", 1, 5, "T"},
        {"Key Y", "Y", "", "", 7, 1, "Y"},
        {"Key U", "U", "", "", 1, 0, "U"},
        {"Key I", "I", "", "", 0, 6, "I"},
        {"Key O", "O", "", "", 1, 6, "O"},
        {"Key P", "P", "", "", 0, 3, "P"},
        {"Key [", "[", "{", "", 1, 3, "["},
        {"Key ]", "]", "}", "", 0, 7, "]"},
        {"Key Delete", "DELETE", "", "", 1, 7, "Backspace, Delete", 1.6f, kModifier},
        gap(1.0f),
        {"Key Left", "←", "", "", 1, 2, "Left", 1.0f, kAccent},
        {"Key Right", "→", "", "", 0, 2, "Right", 1.0f, kAccent}},
       0.5f},
      {{{"Key Ctrl", "CTRL", "", "", 8, 0, "Left Ctrl, Right Ctrl", 1.0f, kShift},
        {"Key Caps", "CAPS", "", "", 8, 1, "CapsLock", 1.0f, kModifier},
        {"Key A", "A", "", "", 4, 4, "A"},
        {"Key S", "S", "", "", 7, 4, "S"},
        {"Key D", "D", "", "", 4, 5, "D"},
        {"Key F", "F", "", "", 7, 5, "F"},
        {"Key G", "G", "", "", 4, 0, "G"},
        {"Key H", "H", "", "", 7, 0, "H"},
        {"Key J", "J", "", "", 4, 6, "J"},
        {"Key K", "K", "", "", 7, 6, "K"},
        {"Key L", "L", "", "", 4, 3, "L"},
        {"Key ;", ";", ":", "", 7, 3, ";"},
        {"Key '", "'", "\"", "", 4, 7, "'"},
        {"Key Go", "GO ↵", "", "", 7, 7, "Return, Keypad Enter", 2.1f, kModifier},
        gap(1.0f),
        {"Key Down", "↓", "", "", 7, 2, "Down", 1.0f, kAccent},
        {"Key No", "NO", "", "", 4, 2, "Insert", 1.0f, kAccent}},
       0.3f},
      {{{"Key Sym", "SYM", "", "", 5, 7, "Left Alt, Right Alt", 1.0f, kShift},
        {"Key Shift", "SHIFT", "", "", 8, 2, "Left Shift, Right Shift", 1.5f, kShift},
        {"Key Z", "Z", "", "", 6, 5, "Z"},
        {"Key X", "X", "", "", 5, 1, "X"},
        {"Key C", "C", "", "", 6, 1, "C"},
        {"Key V", "V", "", "", 5, 4, "V"},
        {"Key B", "B", "", "", 6, 4, "B"},
        {"Key N", "N", "", "", 6, 0, "N"},
        {"Key M", "M", "", "", 6, 6, "M"},
        {"Key ,", ",", "<", "", 5, 6, ","},
        {"Key .", ".", ">", "", 6, 3, "."},
        {"Key /", "/", "?", "", 5, 3, "/"},
        {"Key Shift", "SHIFT", "", "", 8, 2, "", 1.5f, kShift},
        {"Key Sym", "SYM", "", "", 5, 7, "", 1.0f, kShift},
        gap(1.0f),
        {"Key Page Back", "<|||", "", "", 5, 2, "Keypad 7", 1.0f, kAccent},
        {"Key Page On", "|||>", "", "", 6, 2, "Keypad 9", 1.0f, kAccent}},
       0.0f},
      {{{"Key Space", "", "", "", 5, 0, "Space", 8.0f}}, 3.2f},
  };
  return kRows;
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, std::span<const std::uint8_t> rom)
    : keys_(controller, keyboard_rows()), caps_key_(keys_.key_index("Key Caps")) {
  std::copy_n(rom.begin(), std::min(rom.size(), kRomSize), rom_.begin());
  constexpr std::array<const char*, kContacts> kNames = {"Left", "Down", "Right", "Up", "Fire"};
  for (std::size_t stick = 0; stick < kSticks; ++stick) {
    const std::string player = "P" + std::to_string(stick + 1) + " ";
    for (std::size_t contact = 0; contact < kContacts; ++contact) {
      stick_buttons_[stick][contact] = controller.add_button(player + kNames[contact], "Joystick");
    }
  }
  for (std::size_t paddle = 0; paddle < paddle_axes_.size(); ++paddle) {
    paddle_axes_[paddle] =
        controller.add_axis("Paddle " + std::to_string(paddle + 1), {0, 255, kPaddleCentre}, "Paddles");
  }
  paddles_.fill(kPaddleCentre);
}

std::map<std::string, std::string> Keyboard::bindings() {
  auto bindings = MatrixKeyboard::bindings(keyboard_rows());
  for (std::size_t stick = 1; stick <= kSticks; ++stick) {
    const std::string pad = "Pad" + std::to_string(stick) + " ";
    const std::string player = "P" + std::to_string(stick) + " ";
    for (const std::string direction : {"Up", "Down", "Left", "Right"}) {
      bindings[player + direction] = pad + direction + ", " + pad + "LStick" + direction;
    }
    bindings[player + "Fire"] = pad + "A";
  }
  return bindings;
}

void Keyboard::power_on(std::int64_t now) {
  start_ = -(now / kClocksPerCycle); // its processor counts from 0 again
  caps_ = false;
  key_place_ = 0;
  adc_input_ = 0;
  adc_result_ = 0;
  adc_ends_ = 0;
  line_ = true;
  receiving_ = false;
  bits_ = 0;
  shift_ = 0;
  character_ = -1;
  cpu_.power_on();
}

void Keyboard::sample(const emu::InputFrame& input) {
  keys_.sample(input);
  for (std::size_t row = 0; row < rows_.size(); ++row) {
    rows_[row] = keys_.line(row);
  }
  const bool caps = keys_.pressed(caps_key_);
  if (caps && !caps_held_) {
    caps_ = !caps_;
  }
  caps_held_ = caps;
  modifiers_ = keys_.line(kModifierLine) & ~kCapsContact;
  if (caps_) {
    modifiers_ |= kCapsContact;
  }
  constexpr std::array<int, kContacts> kBits = {0x01, 0x02, 0x04, 0x08, 0x80};
  for (std::size_t stick = 0; stick < kSticks; ++stick) {
    int contacts = 0xFF;
    for (std::size_t contact = 0; contact < kContacts; ++contact) {
      if (input.pressed(stick_buttons_[stick][contact])) {
        contacts &= ~kBits[contact];
      }
    }
    sticks_[stick] = static_cast<std::uint8_t>(contacts);
  }
  for (std::size_t paddle = 0; paddle < paddles_.size(); ++paddle) {
    paddles_[paddle] = static_cast<std::uint8_t>(std::clamp(input.axis(paddle_axes_[paddle]), 0, 255));
  }
}

void Keyboard::run_to(std::int64_t now) {
  const std::int64_t until = start_ + now / kClocksPerCycle;
  while (cpu_.cycles() < until) {
    if (adc_ends_ != 0 && cpu_.cycles() >= adc_ends_) {
      adc_ends_ = 0;
      adc_result_ = adc_input_ < paddles_.size() ? paddles_[adc_input_] : static_cast<std::uint8_t>(kPaddleCentre);
      cpu_.set_irq(true);
    }
    cpu_.step();
  }
  sample_line(cpu_.cycles());
}

std::optional<std::uint8_t> Keyboard::take_character() {
  if (character_ < 0) {
    return std::nullopt;
  }
  return static_cast<std::uint8_t>(std::exchange(character_, -1));
}

std::uint8_t Keyboard::read(std::uint16_t address) const {
  const std::size_t select = (address >> 8) & 7u;
  switch (address >> 12) {
  case 0x5:
    return select < kSticks ? sticks_[select] : std::uint8_t{0xFF};
  case 0xD:
    return adc_result_;
  case 0xF:
    return rom_[address % kRomSize];
  default:
    return 0xFF;
  }
}

void Keyboard::write(std::uint16_t address, std::uint8_t /*value*/) {
  switch (address >> 12) {
  case 0x7:
    adc_ends_ = cpu_.cycles() + kAdcCycles;
    break;
  case 0x9:
    cpu_.set_irq(false);
    break;
  case 0xB:
    adc_input_ = static_cast<std::uint8_t>((address >> 8) & 7);
    break;
  default:
    break;
  }
}

std::uint8_t Keyboard::port_in(int port) {
  if (port != 0) {
    return 0xFA; // port 2: the mode the 6803 starts in, 2, and the serial input high
  }
  polled_ = true;
  const std::uint32_t contacts = (key_place_ & 0x40) != 0 ? modifiers_ : rows_[(key_place_ >> 3) & 7u];
  const bool down = (contacts & (1u << (key_place_ & 7u))) != 0;
  return static_cast<std::uint8_t>(key_place_ | (down ? 0x80 : 0));
}

// The line was as it is until now: whatever bits lay in that time have its level.
void Keyboard::line_changed(bool high, std::int64_t time) {
  sample_line(time);
  if (!receiving_ && line_ && !high) {
    receiving_ = true;
    bits_ = 0;
    next_bit_ = time + kBitCycles + kBitCycles / 2;
  }
  line_ = high;
}

void Keyboard::sample_line(std::int64_t until) {
  constexpr int kDataBits = 8;
  while (receiving_ && next_bit_ < until) {
    if (bits_ == kDataBits) { // the stop bit
      receiving_ = false;
      character_ = shift_;
      return;
    }
    shift_ = static_cast<std::uint8_t>((shift_ >> 1) | (line_ ? 0x80 : 0));
    ++bits_;
    next_bit_ += kBitCycles;
  }
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("nabu_keyboard", 1, [&] {
    archive.sync("start", start_);
    archive.sync_array("rows", std::span(rows_));
    archive.sync("modifiers", modifiers_);
    archive.sync_array("sticks", std::span(sticks_));
    archive.sync_array("paddles", std::span(paddles_));
    archive.sync("caps", caps_);
    archive.sync("caps_held", caps_held_);
    archive.sync("polled", polled_);
    archive.sync("key_place", key_place_);
    archive.sync("adc_input", adc_input_);
    archive.sync("adc_result", adc_result_);
    archive.sync("adc_ends", adc_ends_);
    archive.sync("line", line_);
    archive.sync("receiving", receiving_);
    archive.sync("bits", bits_);
    archive.sync("shift", shift_);
    archive.sync("next_bit", next_bit_);
    archive.sync("character", character_);
    cpu_.sync_state(archive);
  });
}

} // namespace vitrine::cores::nabu

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/z80ne/panel.h"

#include <array>
#include <string>
#include <string_view>

namespace vitrine::cores {

namespace {

using boards::BoardPanel;
using boards::Colour;

// The LX384's 4 x 4 keys as they sit on its face, top left to bottom right (the magazine's photograph and MAME's
// artwork): 7 8 9 A over 4 5 6 B over 1 2 3 C over 0 F E D.
constexpr int kKeypadDigits[4][4] = {{7, 8, 9, 10}, {4, 5, 6, 11}, {1, 2, 3, 12}, {0, 15, 14, 13}};

constexpr char kHexDigits[] = "0123456789ABCDEF";

constexpr Colour kBoard{38, 40, 44};
constexpr Colour kPlate{146, 158, 174};
constexpr Colour kDigitRed{255, 48, 28};
constexpr Colour kCap{52, 54, 60};
constexpr Colour kInk{238, 238, 230};
constexpr Colour kControlCap{64, 66, 74};
constexpr Colour kResetCap{150, 36, 32};

} // namespace

Panel::Panel() : panel_(kWidth, kHeight, kBoard) {
  boards::Drawing& board = panel_.board();
  board.box(40, 26, kWidth - 80, 120, 10, kPlate);
  board.text("LX.384", {120, 62}, 20, {60, 66, 78});
  board.text("Nuova Elettronica", {590, 40}, 14, {78, 86, 100});
  board.text("Z80", {60, 520}, 22, {150, 156, 166});
  board.shaded_box(48, 132, 480, 404, 10, {30, 31, 34}, {22, 23, 26});

  // The eight digits: port F0 is the rightmost, port F7 the leftmost.
  for (std::size_t digit = 0; digit < kDigits; ++digit) {
    BoardPanel::Digit shape;
    shape.centre = {692.0 - static_cast<double>(digit) * 60.0, 86};
    shape.height = 46;
    shape.colour = kDigitRed;
    panel_.add_digit(shape);
  }

  BoardPanel::Key reset;
  reset.control = "Reset";
  reset.x = 66;
  reset.y = 150;
  reset.width = 84;
  reset.height = 84;
  reset.label = "RST";
  reset.cap = kResetCap;
  reset.ink = kInk;
  reset.label_height = 22;
  panel_.add_key(reset);

  BoardPanel::Key ctrl;
  ctrl.control = "Hex CTRL";
  ctrl.x = 66;
  ctrl.y = 340;
  ctrl.width = 84;
  ctrl.height = 84;
  ctrl.label = "CTRL";
  ctrl.cap = kControlCap;
  ctrl.ink = kInk;
  ctrl.label_height = 18;
  panel_.add_key(ctrl);

  for (int row = 0; row < 4; ++row) {
    for (int column = 0; column < 4; ++column) {
      const int hex = kKeypadDigits[row][column];
      BoardPanel::Key key;
      key.control = std::string("Hex ") + kHexDigits[hex];
      key.x = 190.0 + static_cast<double>(column) * 96.0;
      key.y = 152.0 + static_cast<double>(row) * 88.0;
      key.width = 82;
      key.height = 76;
      key.label = std::string(1, kHexDigits[hex]);
      key.cap = kCap;
      key.ink = kInk;
      key.label_height = 34;
      panel_.add_key(key);
    }
  }
  panel_.finish();
  drawn_down_.assign(panel_.keys().size(), false);
  for (std::size_t index = 0; index < key_values_.size(); ++index) {
    key_values_[index] = static_cast<std::uint8_t>(0xF0 | index);
  }
}

std::uint8_t Panel::read_keys() const {
  // CTRL is a line of its own, read as it is; the sixteen keys come from the sampled table.
  std::uint8_t value = static_cast<std::uint8_t>(key_values_[scan_counter_] & ~0x10);
  if (ctrl_down_) {
    value = static_cast<std::uint8_t>(value | 0x10);
  }
  return value;
}

void Panel::add_buttons(emu::ControllerDefinition& controller) {
  for (std::size_t hex = 0; hex < kKeys; ++hex) {
    key_buttons_[hex] = controller.add_button(std::string("Hex ") + kHexDigits[hex], "Keypad");
  }
  ctrl_button_ = controller.add_button("Hex CTRL", "Keypad");
}

void Panel::sample(const emu::InputFrame& input, std::size_t reset_button) {
  reset_button_ = reset_button;
  down_ = 0;
  for (std::size_t hex = 0; hex < kKeys; ++hex) {
    if (input.pressed(key_buttons_[hex])) {
      down_ = static_cast<std::uint16_t>(down_ | (1u << hex));
    }
  }
  ctrl_down_ = input.pressed(ctrl_button_);
  reset_down_ = input.pressed(reset_button_);
}

void Panel::power_on() {
  lit_.fill(0);
  reset();
  meter_.clear();
}

void Panel::reset() {
  for (std::size_t index = 0; index < key_values_.size(); ++index) {
    key_values_[index] = static_cast<std::uint8_t>(0xF0 | index);
  }
  scan_counter_ = 0x0F;
  downsample_ = kDownsample;
}

void Panel::tick(std::int64_t now) {
  // The LX383 stops the counter on a held key: while the key the counter addresses is down its clock is gated, so
  // port F0 shows that key's slot (and bit 7) until it is released; the monitor's key routine times that out.
  if ((key_values_[scan_counter_] & 0x80) == 0) {
    scan_counter_ = static_cast<std::uint8_t>((scan_counter_ - 1) & 0x0F);
  }
  if (--downsample_ == 0) {
    downsample_ = kDownsample;
    for (std::size_t index = 0; index < key_values_.size(); ++index) {
      std::uint8_t value = static_cast<std::uint8_t>(index);
      if ((down_ & (1u << index)) != 0) {
        value = static_cast<std::uint8_t>(value | 0x80);
      }
      if (ctrl_down_) {
        value = static_cast<std::uint8_t>(value | 0x10);
      }
      key_values_[index] = value;
    }
  }
  // The counter's low three bits address both the display RAM and the lit digit's cathode.
  const std::size_t digit = scan_counter_ & 7u;
  meter_.show(now, 1u << digit, lit_[digit]);
}

namespace {

// The sixteen keys' numbers from their control names ("Hex 0".."Hex F"): 0..15.
std::size_t hex_of(std::string_view control) {
  const char c = control.back();
  return static_cast<std::size_t>(c <= '9' ? c - '0' : c - 'A' + 10);
}

} // namespace

emu::VideoView Panel::draw() {
  const auto& keys = panel_.keys();
  for (std::size_t index = 0; index < keys.size(); ++index) {
    const std::string& control = keys[index].control;
    if (control == "Reset") {
      drawn_down_[index] = reset_down_;
    } else if (control == "Hex CTRL") {
      drawn_down_[index] = ctrl_down_;
    } else {
      drawn_down_[index] = (down_ & (1u << hex_of(control))) != 0;
    }
  }
  panel_.draw(meter_, {}, drawn_down_);
  return panel_.view();
}

void Panel::sync_state(emu::StateArchive& archive) {
  archive.section("panel", 1, [&] {
    archive.sync("scan_counter", scan_counter_);
    archive.sync("downsample", downsample_);
    archive.sync("down", down_);
    archive.sync("ctrl_down", ctrl_down_);
    archive.sync("reset_down", reset_down_);
    archive.sync_array("lit", std::span(lit_));
    archive.sync_array("key_values", std::span(key_values_));
  });
  meter_.sync_state(archive, "digits");
}

} // namespace vitrine::cores

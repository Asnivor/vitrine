// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/nes/controllers.h"

#include "cores/shared/barcode_keys.h"

#include <algorithm>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>

namespace vitrine::cores::nes {
namespace {

constexpr std::int32_t kPaddleMost = 160;
constexpr std::uint32_t kOnes = 0xFFFFFF00U; // what comes after a pad's eight buttons

constexpr std::array<const char*, 4> kHyperShot = {"Hyper Shot 1 Run", "Hyper Shot 1 Jump", "Hyper Shot 2 Run",
                                                   "Hyper Shot 2 Jump"};
constexpr std::array<const char*, 21> kMahjong = {"A",   "B",   "C",   "D",   "E",     "F",     "G",
                                                  "H",   "I",   "J",   "K",   "L",     "M",     "N",
                                                  "Kan", "Pon", "Chi", "Ron", "Reach", "Start", "Select"};
// In the order of the two halves that the program chooses between
constexpr std::array<const char*, 8> kBag = {"Left Hook", "Move Right", "Move Left", "Right Hook",
                                             "Left Jab",  "Body",       "Right Jab", "Straight"};
constexpr std::int32_t kDialMost = 0x72;

} // namespace

Controllers::Controllers(emu::ControllerDefinition& definition, bool famicom) : famicom_(famicom) {
  // In the order in which they are read
  constexpr std::array<const char*, kPadButtons> kNames = {"A", "B", "Select", "Start", "Up", "Down", "Left", "Right"};
  for (std::size_t pad = 0; pad < kPads; ++pad) {
    const std::string player = std::to_string(pad + 1);
    for (std::size_t button = 0; button < kPadButtons; ++button) {
      pad_buttons_[pad][button] = definition.add_button("P" + player + " " + kNames[button], "Player " + player);
    }
  }
  microphone_ = definition.add_button("P2 Microphone", "Player 2");
  trigger_ = definition.add_button("Zapper Trigger", "Zapper");
  aim_axis_x_ = definition.add_axis("Zapper X", {0, kAcross, kAcross / 2}, "Zapper");
  aim_axis_y_ = definition.add_axis("Zapper Y", {0, kDown, kDown / 2}, "Zapper");
  paddle_button_ = definition.add_button("Paddle Fire", "Paddle");
  paddle_axis_ = definition.add_axis("Paddle X", {0, kPaddleMost, kPaddleMost / 2}, "Paddle");
  for (std::size_t button = 0; button < kMatButtons; ++button) {
    mat_buttons_[button] = definition.add_button("Power Pad " + std::to_string(button + 1), "Power Pad");
  }
  for (std::size_t button = 0; button < kHyperShotButtons; ++button) {
    hyper_shot_buttons_[button] = definition.add_button(kHyperShot[button], "Hyper Shot");
  }
  for (std::size_t button = 0; button < kPartyTaps; ++button) {
    party_buttons_[button] = definition.add_button("Party Tap " + std::to_string(button + 1), "Party Tap");
  }
  for (std::size_t button = 0; button < kMahjongButtons; ++button) {
    mahjong_buttons_[button] = definition.add_button(std::string("Mahjong ") + kMahjong[button], "Mahjong controller");
  }
  for (std::size_t button = 0; button < kSensors; ++button) {
    bag_buttons_[button] = definition.add_button(std::string("Bag ") + kBag[button], "Punching bag");
  }
  dial_axis_ = definition.add_axis("Pachinko X", {0, kDialMost, 0}, "Pachinko controller");
  pen_axes_ = {definition.add_axis("Tablet X", {0, kAcross, kAcross / 2}, "Tablet"),
               definition.add_axis("Tablet Y", {0, kDown, kDown / 2}, "Tablet")};
  pen_button_ = definition.add_button("Tablet Pen", "Tablet");
  tablet_button_ = definition.add_button("Tablet Button", "Tablet");
}

std::map<std::string, std::string> Controllers::bindings() {
  std::map<std::string, std::string> all{
      {"Zapper Trigger", "Mouse Left"},  {"Paddle Fire", "Mouse Left"},      {"P2 Microphone", "M"},
      {"Disk Side", "Backspace"},        {"Hyper Shot 1 Run", "Z, Pad1 X"},  {"Hyper Shot 1 Jump", "X, Pad1 A"},
      {"Hyper Shot 2 Run", "N, Pad2 X"}, {"Hyper Shot 2 Jump", "M, Pad2 A"}, {"Bag Left Hook", "Keypad 7"},
      {"Bag Straight", "Keypad 8"},      {"Bag Right Hook", "Keypad 9"},     {"Bag Left Jab", "Keypad 4"},
      {"Bag Body", "Keypad 5"},          {"Bag Right Jab", "Keypad 6"},      {"Bag Move Left", "Keypad 1"},
      {"Bag Move Right", "Keypad 3"},    {"Tablet Pen", "Mouse Left"},       {"Tablet Button", "Mouse Right"}};
  // the mat, as it lies on the floor
  constexpr std::string_view kMat = "1234QWERASDF";
  for (std::size_t button = 0; button < kMat.size(); ++button) {
    all["Power Pad " + std::to_string(button + 1)] = std::string(1, kMat[button]);
  }
  for (std::size_t button = 0; button < kPartyTaps; ++button) {
    all["Party Tap " + std::to_string(button + 1)] = std::to_string(button + 1);
  }
  constexpr std::array<const char*, kMahjongButtons - 14> kMahjongOthers = {"P", "Q", "R", "S", "T", "Return", "Tab"};
  for (std::size_t button = 0; button < kMahjongButtons; ++button) {
    all[std::string("Mahjong ") + kMahjong[button]] = button < 14 ? kMahjong[button] : kMahjongOthers[button - 14];
  }
  BarcodeKeys::add_bindings(all);
  return all;
}

void Controllers::power_on() {
  strobe_ = false;
  lines_ = 0;
  drawn_ = 0;
  main_ = {};
  extra_ = {};
  last_ = {};
}

void Controllers::sample(const emu::InputFrame& input) {
  for (std::size_t pad = 0; pad < kPads; ++pad) {
    unsigned held = 0;
    for (std::size_t button = 0; button < kPadButtons; ++button) {
      held |= input.pressed(pad_buttons_[pad][button]) ? 1U << button : 0U;
    }
    // A cross can't be pressed on both sides, and some games go wrong if it is
    constexpr unsigned kUpDown = 0x30;
    constexpr unsigned kLeftRight = 0xC0;
    held &= (held & kUpDown) == kUpDown ? ~kUpDown : ~0U;
    held &= (held & kLeftRight) == kLeftRight ? ~kLeftRight : ~0U;
    held_[pad] = static_cast<std::uint8_t>(held);
  }
  mat_ = 0;
  for (std::size_t button = 0; button < kMatButtons; ++button) {
    mat_ = static_cast<std::uint16_t>(mat_ | (input.pressed(mat_buttons_[button]) ? 1U << button : 0U));
  }
  speaks_ = input.pressed(microphone_) && !speaks_; // a voice goes up and down
  pulled_ = input.pressed(trigger_);
  fires_ = input.pressed(paddle_button_);
  aim_x_ = std::clamp(input.axis(aim_axis_x_), 0, kAcross);
  aim_y_ = std::clamp(input.axis(aim_axis_y_), 0, kDown);
  const auto pressed = [&input](std::span<const std::size_t> buttons) {
    std::uint32_t all = 0;
    for (std::size_t button = 0; button < buttons.size(); ++button) {
      all |= input.pressed(buttons[button]) ? 1U << button : 0U;
    }
    return all;
  };
  switch (plugged_) {
  case Plugged::HyperShot:
    pressed_ = pressed(hyper_shot_buttons_);
    break;
  case Plugged::PartyTap:
    pressed_ = pressed(party_buttons_);
    break;
  case Plugged::Mahjong:
    pressed_ = pressed(mahjong_buttons_);
    break;
  case Plugged::PunchingBag:
    pressed_ = pressed(bag_buttons_);
    break;
  case Plugged::Tablet: {
    // Its sheet is larger than the picture, whose place on it was found with the games' own pointers.
    constexpr std::int32_t kLeft = 8;
    constexpr std::int32_t kAbove = 12;
    const auto x = static_cast<std::uint32_t>(std::clamp(input.axis(pen_axes_[0]), 0, kAcross) * 240 / 256 + kLeft);
    const auto y = static_cast<std::uint32_t>(
        std::clamp(std::clamp(input.axis(pen_axes_[1]), 0, kDown) * 256 / 240 - kAbove, 0, 255));
    pressed_ = x << 10 | y << 2 | (input.pressed(pen_button_) ? 2U : 0U) | (input.pressed(tablet_button_) ? 1U : 0U);
    break;
  }
  default:
    pressed_ = 0;
    break;
  }
  dial_ = static_cast<std::uint8_t>(std::clamp(input.axis(dial_axis_), 0, kDialMost));
  constexpr std::int32_t kPaddleLeast = 0x54; // the knob's left end
  paddle_ = static_cast<std::uint8_t>(kPaddleLeast + std::clamp(input.axis(paddle_axis_), 0, kPaddleMost));
}

void Controllers::strobe(std::uint8_t value) {
  if (plugged_ == Plugged::Tablet) {
    clock_tablet(value);
  }
  lines_ = value & 7;
  const bool was = strobe_;
  strobe_ = (value & 1) != 0;
  if (strobe_ || was) { // what it ends with counts: the Mahjong controller's row comes with that
    latch();
  }
}

void Controllers::latch() {
  constexpr std::uint8_t kNoStartSelect = 0xF3;
  main_ = {held_[0] | kOnes, held_[1] | kOnes};
  extra_ = {};
  if (famicom_) {
    main_[1] = (held_[1] & kNoStartSelect) | kOnes;
  }
  switch (plugged_) {
  case Plugged::Pads:
  case Plugged::BarcodeBattler: // its lead is at the console's side
    break;
  case Plugged::Four:
    if (famicom_) { // they are on lines of their own
      extra_ = {held_[2] | kOnes, held_[3] | kOnes};
    } else { // the third and fourth come after, and then a mark
      constexpr std::array<std::uint32_t, 2> kMarks = {0xFF080000U, 0xFF040000U};
      main_ = {held_[0] | static_cast<std::uint32_t>(held_[2]) << 8 | kMarks[0],
               held_[1] | static_cast<std::uint32_t>(held_[3]) << 8 | kMarks[1]};
    }
    break;
  case Plugged::Zapper:
    if (!famicom_) {
      main_[1] = 0;
    }
    break;
  case Plugged::Paddle: {
    unsigned knob = ~static_cast<unsigned>(paddle_);
    std::uint32_t reversed = 0;
    for (int bit = 0; bit < 8; ++bit) {
      reversed = reversed << 1 | (knob & 1U);
      knob >>= 1;
    }
    extra_[1] = reversed;
    if (!famicom_) {
      main_[1] = 0;
    }
    break;
  }
  case Plugged::BandaiGun: // a controller with a gun for its A
    extra_[0] = (held_[0] & 0xFEU) | kOnes;
    break;
  case Plugged::PartyTap: // three at a time, and then a mark
    extra_[1] = pressed_ | 5U << 6 | 5U << 9 | 5U << 12;
    break;
  case Plugged::Mahjong: {
    // Three rows, of which the program chooses one; with none it gets the letters' two at once
    const auto bits = [this](std::initializer_list<unsigned> buttons) {
      unsigned row = 0;
      unsigned place = 0;
      for (const unsigned button : buttons) {
        row |= (pressed_ >> button & 1U) << place++;
      }
      return row;
    };
    constexpr unsigned kNone = 31;
    const unsigned late = bits({kNone, kNone, 13, 12, 11, 10, 9, 8});
    const unsigned early = bits({7, 6, 5, 4, 3, 2, 1, 0});
    const unsigned calls = bits({kNone, 17, 18, 16, 15, 14, 19, 20});
    extra_[1] = std::array{late | early, late, early, calls}[lines_ >> 1];
    break;
  }
  case Plugged::Pachinko: {
    std::uint32_t report = held_[0] | 0x100U;
    for (unsigned bit = 0; bit < 7; ++bit) {
      report |= (~unsigned{dial_} >> (6 - bit) & 1U) << (9 + bit);
    }
    extra_[0] = report | 0xFFFF0000U;
    break;
  }
  case Plugged::HyperShot:
  case Plugged::PunchingBag:
  case Plugged::Tablet:
    break;
  case Plugged::PowerPad: {
    if (famicom_) {
      break; // the Family Trainer's mat is read a row at a time
    }
    constexpr std::array<std::uint8_t, 8> kFirst = {2, 1, 5, 9, 6, 10, 11, 7};
    constexpr std::array<std::uint8_t, 4> kSecond = {4, 3, 12, 8};
    main_[1] = kOnes;
    extra_[1] = 0xFFFFFFF0U;
    for (std::size_t at = 0; at < kFirst.size(); ++at) {
      main_[1] |= (mat_ >> (kFirst[at] - 1) & 1U) << at;
    }
    for (std::size_t at = 0; at < kSecond.size(); ++at) {
      extra_[1] |= (mat_ >> (kSecond[at] - 1) & 1U) << at;
    }
    break;
  }
  }
}

std::uint8_t Controllers::read(std::size_t port, bool clocks, bool light) {
  if (!clocks) {
    return last_[port];
  }
  if (strobe_) {
    latch();
  }
  const auto main = static_cast<unsigned>(main_[port] & 1U);
  if (!strobe_) {
    main_[port] = main_[port] >> 1 | 0x80000000U;
  }
  constexpr unsigned kThird = 8;
  constexpr unsigned kFourth = 16;
  unsigned value = main;
  if (famicom_ && port == 0 && speaks_) {
    value |= 4;
  }
  if (famicom_ && (plugged_ >= Plugged::HyperShot || plugged_ == Plugged::PowerPad)) {
    value |= read_expansion(port, light);
    last_[port] = static_cast<std::uint8_t>(value);
    return last_[port];
  }
  const auto extra = static_cast<unsigned>(extra_[port] & 1U);
  if (!strobe_) {
    extra_[port] >>= 1;
  }
  switch (plugged_) {
  case Plugged::Pads:
  case Plugged::BarcodeBattler: // its lead is at the console's side
    break;
  case Plugged::Four:
    value |= famicom_ ? extra << 1 : 0U;
    break;
  case Plugged::Zapper:
    if (port == 1) {
      value = (famicom_ ? main : 0U) | (light ? 0U : kThird) | (pulled_ ? kFourth : 0U);
    }
    break;
  case Plugged::Paddle:
    if (famicom_) {
      value |= port == 0 ? (fires_ ? 2U : 0U) : extra << 1;
    } else if (port == 1) {
      value = (fires_ ? kThird : 0U) | extra << 4;
    }
    break;
  case Plugged::PowerPad:
    if (!famicom_ && port == 1) {
      value = main << 3 | extra << 4;
    }
    break;
  default:
    break;
  }
  last_[port] = static_cast<std::uint8_t>(value);
  return last_[port];
}

// What the expansion port adds to a read.
unsigned Controllers::read_expansion(std::size_t port, bool light) {
  const auto shift = [this, port](unsigned bits) {
    const auto value = static_cast<unsigned>(extra_[port] & ((1U << bits) - 1));
    if (!strobe_) {
      extra_[port] >>= bits;
    }
    return value;
  };
  if (port == 0) {
    return plugged_ == Plugged::BandaiGun || plugged_ == Plugged::Pachinko ? shift(1) << 1 : 0;
  }
  switch (plugged_) {
  case Plugged::HyperShot: // each player's two buttons, if their line is low
    return ((lines_ & 2) == 0 ? (pressed_ & 3U) << 1 : 0U) | ((lines_ & 4) == 0 ? (pressed_ >> 2 & 3U) << 3 : 0U);
  case Plugged::BandaiGun:
    return (light ? 0U : 8U) | (pulled_ ? 16U : 0U);
  case Plugged::PartyTap:
    return shift(3) << 2;
  case Plugged::Mahjong:
    return shift(1) << 1;
  case Plugged::PunchingBag:
    return (~pressed_ >> ((lines_ & 2) != 0 ? 4 : 0) & 15U) << 1;
  case Plugged::Tablet: {
    constexpr unsigned kTop = 18; // the first bit comes with the first step
    const unsigned busy = (lines_ & 3) == 1 ? 4U : 0U;
    return busy == 0 && (lines_ & 1) == 0 ? 0U : ((drawn_ >> kTop & 1U) != 0 ? 0U : 8U) | busy;
  }
  case Plugged::PowerPad: { // a 0 for a foot on the mat, in the rows whose line is low; the first line has the last row
    unsigned feet = 0;
    for (unsigned row = 0; row < 3; ++row) {
      if ((lines_ >> row & 1) == 0) {
        for (unsigned column = 0; column < 4; ++column) {
          feet |= (mat_ >> ((2 - row) * 4 + 3 - column) & 1U) << column;
        }
      }
    }
    return (~feet & 15U) << 1;
  }
  default:
    return 0;
  }
}

// The tablet takes what it saw when the first line goes up, and goes on to the next bit each time the second does.
void Controllers::clock_tablet(std::uint8_t value) {
  constexpr std::uint32_t kReport = 0x3FFFF;
  if ((value & 1) == 0) {
    drawn_ = pressed_ & kReport;
  } else if ((value & 2) != 0 && (lines_ & 2) == 0) {
    drawn_ = drawn_ << 1;
  }
}

void Controllers::sync_state(emu::StateArchive& archive) {
  archive.section("nes_controllers", 2, [&] {
    archive.sync_array("held", std::span(held_));
    archive.sync("mat", mat_);
    archive.sync("speaks", speaks_);
    archive.sync("pulled", pulled_);
    archive.sync("fires", fires_);
    archive.sync("aim_x", aim_x_);
    archive.sync("aim_y", aim_y_);
    archive.sync("paddle", paddle_);
    archive.sync("pressed", pressed_);
    archive.sync("dial", dial_);
    archive.sync("drawn", drawn_);
    archive.sync("lines", lines_);
    archive.sync("strobe", strobe_);
    archive.sync_array("main", std::span(main_));
    archive.sync_array("extra", std::span(extra_));
    archive.sync_array("last", std::span(last_));
  });
  if (archive.is_reading()) {
    aim_x_ = std::clamp(aim_x_, 0, kAcross);
    aim_y_ = std::clamp(aim_y_, 0, kDown);
  }
}

} // namespace vitrine::cores::nes

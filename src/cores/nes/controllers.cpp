// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/nes/controllers.h"

#include "cores/shared/barcode_keys.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::nes {
namespace {

constexpr std::int32_t kPaddleMost = 160;
constexpr std::uint32_t kOnes = 0xFFFFFF00U; // what comes after a pad's eight buttons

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
}

std::map<std::string, std::string> Controllers::bindings() {
  std::map<std::string, std::string> all{{"Zapper Trigger", "Mouse Left"},
                                         {"Paddle Fire", "Mouse Left"},
                                         {"P2 Microphone", "M"},
                                         {"Disk Side", "Backspace"}};
  // the mat, as it lies on the floor
  constexpr std::string_view kMat = "1234QWERASDF";
  for (std::size_t button = 0; button < kMat.size(); ++button) {
    all["Power Pad " + std::to_string(button + 1)] = std::string(1, kMat[button]);
  }
  BarcodeKeys::add_bindings(all);
  return all;
}

void Controllers::power_on() {
  strobe_ = false;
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
  constexpr std::int32_t kPaddleLeast = 0x54; // the knob's left end
  paddle_ = static_cast<std::uint8_t>(kPaddleLeast + std::clamp(input.axis(paddle_axis_), 0, kPaddleMost));
}

void Controllers::strobe(std::uint8_t value) {
  strobe_ = (value & 1) != 0;
  if (strobe_) {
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
  case Plugged::PowerPad: {
    if (famicom_) {
      break; // the Family Trainer's mat is read in another way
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
  const auto extra = static_cast<unsigned>(extra_[port] & 1U);
  if (!strobe_) {
    main_[port] = main_[port] >> 1 | 0x80000000U;
    extra_[port] >>= 1;
  }
  constexpr unsigned kThird = 8;
  constexpr unsigned kFourth = 16;
  unsigned value = main;
  if (famicom_ && port == 0 && speaks_) {
    value |= 4;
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
  }
  last_[port] = static_cast<std::uint8_t>(value);
  return last_[port];
}

void Controllers::sync_state(emu::StateArchive& archive) {
  archive.section("nes_controllers", 1, [&] {
    archive.sync_array("held", std::span(held_));
    archive.sync("mat", mat_);
    archive.sync("speaks", speaks_);
    archive.sync("pulled", pulled_);
    archive.sync("fires", fires_);
    archive.sync("aim_x", aim_x_);
    archive.sync("aim_y", aim_y_);
    archive.sync("paddle", paddle_);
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

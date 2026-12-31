// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/controller/* (what each answers)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/snes/controllers.h"

#include <algorithm>
#include <cstdlib>
#include <span>
#include <string>
#include <utility>

namespace vitrine::cores::snes {

namespace {

constexpr int kWidth = 256;
constexpr int kMostLines = 239;

constexpr int kPadBits = 16;
constexpr int kMouseBits = 32;
constexpr int kScopeBits = 8;
constexpr int kJustifierBits = 32;
constexpr int kCardBits = 80;

} // namespace

// ---- what is held ----

Player::Player(emu::ControllerDefinition& controller, int number) {
  const std::string start = "P" + std::to_string(number) + " ";
  const std::string group = "Controller " + std::to_string(number);
  constexpr std::array<const char*, 12> kNames = {"B",    "Y",     "Select", "Start", "Up", "Down",
                                                  "Left", "Right", "A",      "X",     "L",  "R"};
  for (std::size_t index = 0; index < kNames.size(); ++index) {
    buttons_[index] = controller.add_button(start + kNames[index], group);
  }
}

void Player::sample(const emu::InputFrame& input) {
  unsigned held = 0;
  for (std::size_t index = 0; index < buttons_.size(); ++index) {
    held |= input.pressed(buttons_[index]) ? 1U << index : 0U;
  }
  // A cross can't be pressed on both sides.
  if ((held & (kUp | kDown)) == (kUp | kDown)) {
    held &= ~unsigned{kDown};
  }
  if ((held & (kLeft | kRight)) == (kLeft | kRight)) {
    held &= ~unsigned{kRight};
  }
  held_ = static_cast<std::uint16_t>(held);
}

void Player::sync_state(emu::StateArchive& archive) { archive.sync("held", held_); }

MouseHand::MouseHand(emu::ControllerDefinition& controller, int number)
    : left_button_(controller.add_button("P" + std::to_string(number) + " Mouse Left", "Mouse")),
      right_button_(controller.add_button("P" + std::to_string(number) + " Mouse Right", "Mouse")),
      axes_{controller.add_axis("P" + std::to_string(number) + " Mouse X", {-127, 127, 0}, "Mouse"),
            controller.add_axis("P" + std::to_string(number) + " Mouse Y", {-127, 127, 0}, "Mouse")} {}

void MouseHand::sample(const emu::InputFrame& input) {
  constexpr int kFarthest = 0x1000;
  left_ = input.pressed(left_button_);
  right_ = input.pressed(right_button_);
  for (std::size_t index = 0; index < axes_.size(); ++index) {
    moved_[index] = std::clamp(moved_[index] + input.axis(axes_[index]), -kFarthest, kFarthest);
  }
}

std::array<int, 2> MouseHand::take_movement() { return std::exchange(moved_, {}); }

void MouseHand::sync_state(emu::StateArchive& archive) {
  archive.sync("left", left_);
  archive.sync("right", right_);
  archive.sync_array("moved", std::span(moved_));
}

GunHand::GunHand(emu::ControllerDefinition& controller, const std::string& name,
                 const std::array<const char*, 4>& buttons) {
  for (const char* button : buttons) {
    if (*button != '\0') {
      buttons_[count_++] = controller.add_button(name + " " + button, "Light gun");
    }
  }
  axes_[0] = controller.add_axis(name + " X", {0, kWidth - 1, kWidth / 2}, "Light gun");
  axes_[1] = controller.add_axis(name + " Y", {0, kMostLines - 1, kMostLines / 2}, "Light gun");
}

void GunHand::sample(const emu::InputFrame& input) {
  unsigned held = 0;
  for (std::size_t index = 0; index < count_; ++index) {
    held |= input.pressed(buttons_[index]) ? 1U << index : 0U;
  }
  held_ = static_cast<std::uint8_t>(held);
  x_ = input.axis(axes_[0]);
  y_ = input.axis(axes_[1]);
}

void GunHand::sync_state(emu::StateArchive& archive) {
  archive.sync("held", held_);
  archive.sync("x", x_);
  archive.sync("y", y_);
}

Hands::Hands(emu::ControllerDefinition& controller)
    : players{{Player(controller, 1), Player(controller, 2), Player(controller, 3), Player(controller, 4),
               Player(controller, 5)}},
      mice{{MouseHand(controller, 1), MouseHand(controller, 2)}},
      scope(controller, "Super Scope", {"Trigger", "Cursor", "Turbo", "Pause"}),
      justifiers{{GunHand(controller, "Justifier 1", {"Trigger", "Start", "", ""}),
                  GunHand(controller, "Justifier 2", {"Trigger", "Start", "", ""})}},
      twin_tap_buttons{{controller.add_button("Twin Tap 1", "Twin Tap"),
                        controller.add_button("Twin Tap 2", "Twin Tap")}} {}

void Hands::sample(const emu::InputFrame& input) {
  for (Player& player : players) {
    player.sample(input);
  }
  for (MouseHand& mouse : mice) {
    mouse.sample(input);
  }
  scope.sample(input);
  for (GunHand& gun : justifiers) {
    gun.sample(input);
  }
  for (std::size_t index = 0; index < twin_tap_held.size(); ++index) {
    twin_tap_held[index] = input.pressed(twin_tap_buttons[index]);
  }
}

void Hands::sync_state(emu::StateArchive& archive) {
  archive.section("hands", 2, [&] {
    for (Player& player : players) {
      player.sync_state(archive);
    }
    for (MouseHand& mouse : mice) {
      mouse.sync_state(archive);
    }
    scope.sync_state(archive);
    for (GunHand& gun : justifiers) {
      gun.sync_state(archive);
    }
    if (archive.section_version() >= 2) {
      archive.sync_array("twin_tap_held", std::span(twin_tap_held));
    }
  });
}

// ---- a port ----

void Port::plug(PortDevice device, std::array<const Player*, 4> players, MouseHand& mouse, const Hands& hands,
                bool two_guns) {
  device_ = device;
  players_ = players;
  mouse_ = &mouse;
  hands_ = &hands;
  two_guns_ = two_guns;
}

void Port::power_on() {
  latched_ = false;
  count_ = {};
  speed_ = 0;
  mouse_bits_ = 0;
  twin_tap_bits_ = 0;
  scope_bits_ = 0;
  turbo_ = turbo_held_ = trigger_held_ = pause_held_ = false;
  second_gun_ = false;
  has_card_ = false;
}

void Port::latch(bool on) {
  if (on == latched_) {
    return;
  }
  latched_ = on;
  count_ = {};
  if (device_ == PortDevice::Mouse && on) {
    latch_mouse();
  } else if (device_ == PortDevice::Justifier && !on) {
    second_gun_ = !second_gun_; // which one looks: they take turns, even when there is one
  } else if (device_ == PortDevice::TwinTap && !on) {
    constexpr unsigned kSignature = 0x7000;
    twin_tap_bits_ = static_cast<std::uint16_t>(kSignature | (hands_->twin_tap_held[0] ? 2U : 0U) |
                                                (hands_->twin_tap_held[1] ? 1U : 0U));
  }
}

unsigned Port::pad_bit(std::size_t which) const {
  const int count = count_[which >> 1];
  return count >= kPadBits ? 1U : players_[which]->held() >> count & 1U;
}

unsigned Port::read(bool select) {
  const auto next = [](std::uint8_t& count, int most) {
    count = static_cast<std::uint8_t>(std::min<int>(count + 1, most));
  };
  switch (device_) {
  case PortDevice::Pad: {
    const unsigned bit = pad_bit(0);
    if (!latched_) {
      next(count_[0], kPadBits);
    }
    return bit;
  }
  case PortDevice::Multitap: {
    if (latched_) {
      return 2; // so the games know it
    }
    const std::size_t pair = select ? 0 : 1;
    const unsigned bits = pad_bit(pair * 2) | pad_bit(pair * 2 + 1) << 1;
    next(count_[pair], kPadBits);
    return bits;
  }
  case PortDevice::Mouse:
    return read_mouse();
  case PortDevice::TwinTap: {
    if (latched_) {
      return 0;
    }
    if (count_[0] >= kPadBits) {
      return 1;
    }
    const unsigned bit = twin_tap_bits_ >> count_[0] & 1U;
    next(count_[0], kPadBits);
    return bit;
  }
  case PortDevice::SuperScope: {
    if (count_[0] == 0) {
      look_at_scope();
    }
    const unsigned bit = count_[0] < kScopeBits ? scope_bits_ >> count_[0] & 1U : 1U;
    next(count_[0], kScopeBits);
    return bit;
  }
  case PortDevice::Justifier: {
    const unsigned bit = read_justifier();
    next(count_[0], kJustifierBits);
    return bit;
  }
  case PortDevice::Barcodes: {
    if (latched_) {
      return 0;
    }
    const unsigned bit = read_barcode();
    next(count_[0], kCardBits);
    if (count_[0] == kCardBits) {
      has_card_ = false; // it has gone over
    }
    return bit;
  }
  default:
    return 0;
  }
}

// Its position is sent as a sign and seven bits, faster in the two quicker of its three speeds.
void Port::latch_mouse() {
  constexpr unsigned kSignature = 0x0001'0000;
  const std::array<int, 2> moved = mouse_->take_movement();
  const auto distance = [this](int steps) {
    constexpr int kMost = 127;
    const unsigned sign = steps < 0 ? 0x80U : 0U;
    const int far = std::abs(steps) * (speed_ + 2) / 2;
    return sign | static_cast<unsigned>(std::min(far, kMost));
  };
  mouse_bits_ = kSignature | (mouse_->right() ? 1U << 23 : 0U) | (mouse_->left() ? 1U << 22 : 0U) |
                static_cast<std::uint32_t>(speed_) << 20 | distance(moved[1]) << 8 | distance(moved[0]);
}

unsigned Port::read_mouse() {
  constexpr int kSpeeds = 3;
  if (latched_) { // a clock pulse now chooses the next speed
    speed_ = static_cast<std::uint8_t>((speed_ + 1) % kSpeeds);
    return 0;
  }
  if (count_[0] >= kMouseBits) {
    return 1;
  }
  return mouse_bits_ >> (kMouseBits - 1 - count_[0]++) & 1U;
}

// Trigger, cursor, turbo, pause, two noughts, nothing seen, noise.
void Port::look_at_scope() {
  const GunHand& scope = hands_->scope;
  const bool trigger = scope.held(0);
  const bool turbo = scope.held(2);
  const bool pause = scope.held(3);
  if (turbo && !turbo_held_) {
    turbo_ = !turbo_; // it is a switch
  }
  const bool fires = trigger && (turbo_ || !trigger_held_);
  const bool pauses = pause && !pause_held_;
  turbo_held_ = turbo;
  trigger_held_ = trigger;
  pause_held_ = pause;
  scope_bits_ = static_cast<std::uint8_t>((fires ? 1U : 0U) | (scope.held(1) ? 2U : 0U) | (turbo_ ? 4U : 0U) |
                                          (pauses ? 8U : 0U));
}

unsigned Port::read_justifier() const {
  constexpr std::uint32_t kSignature = 0x000E'5500; // the first bit is the uppermost
  if (count_[0] >= kJustifierBits) {
    return 1;
  }
  const GunHand& first = hands_->justifiers[0];
  const GunHand& second = hands_->justifiers[1];
  std::uint32_t bits = kSignature;
  bits |= first.held(0) ? 0x80U : 0U;
  bits |= two_guns_ && second.held(0) ? 0x40U : 0U;
  bits |= first.held(1) ? 0x20U : 0U;
  bits |= two_guns_ && second.held(1) ? 0x10U : 0U;
  bits |= second_gun_ ? 0x08U : 0U;
  return bits >> (kJustifierBits - 1 - count_[0]) & 1U;
}

// Twelve noughts, the box's number, eight noughts more, whether there is a card, three flags, and its digits as four
// bits each: by nocash, who has it from the games.
unsigned Port::read_barcode() {
  constexpr unsigned kNumber = 0x000E'0000; // the first bit is the uppermost of 32
  constexpr unsigned kThere = 0x0000'0080;
  constexpr int kHead = 28;
  const int bit = count_[0];
  if (bit < kHead) {
    return (kNumber | (has_card_ ? kThere : 0U)) >> (31 - bit) & 1U;
  }
  if (!has_card_ || bit >= kCardBits) {
    return 0;
  }
  return card_[static_cast<std::size_t>(bit - kHead) / 4] >> (3 - (bit - kHead) % 4) & 1U;
}

void Port::send(const devices::Barcode& card) {
  card_.fill(0); // the blanks before a short number come as noughts
  std::ranges::transform(card.digits(), card_.end() - static_cast<std::ptrdiff_t>(card.digits().size()),
                         [](char digit) { return static_cast<std::uint8_t>(digit - '0'); });
  has_card_ = true;
}

Port::Target Port::target(int lines) const {
  const GunHand* gun = nullptr;
  if (device_ == PortDevice::SuperScope) {
    gun = &hands_->scope;
  } else if (device_ == PortDevice::Justifier && (!second_gun_ || two_guns_)) {
    gun = &hands_->justifiers[second_gun_ ? 1 : 0];
  }
  if (gun == nullptr || gun->y() >= lines) {
    return {};
  }
  return {true, gun->x(), gun->y()};
}

void Port::sync_state(emu::StateArchive& archive) {
  archive.section("port", 2, [&] {
    archive.sync("latched", latched_);
    archive.sync_array("count", std::span(count_));
    archive.sync("speed", speed_);
    archive.sync("mouse_bits", mouse_bits_);
    if (archive.section_version() >= 2) {
      archive.sync("twin_tap_bits", twin_tap_bits_);
    }
    archive.sync("scope_bits", scope_bits_);
    archive.sync("turbo", turbo_);
    archive.sync("turbo_held", turbo_held_);
    archive.sync("trigger_held", trigger_held_);
    archive.sync("pause_held", pause_held_);
    archive.sync("second_gun", second_gun_);
    archive.sync_array("card", std::span(card_));
    archive.sync("has_card", has_card_);
  });
}

} // namespace vitrine::cores::snes

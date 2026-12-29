// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 StrikerX3 and Ymir contributors
// Derived from: Ymir @ d82da4045e libs/ymir-core/src/ymir/hw/smpc/peripheral/*, include/ymir/hw/smpc/peripheral/*
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "cores/saturn/controllers.h"

#include <algorithm>
#include <initializer_list>
#include <span>

namespace vitrine::cores::saturn {
namespace {

constexpr std::uint8_t kSelect = 0x40, kRequest = 0x20, kAnswer = 0x10;

// An analogue stick's place as the cross of a pad, for programs that ask no further.
std::uint16_t cross_of(const Held& held, int low, int high) {
  auto buttons = static_cast<std::uint16_t>(held.buttons | 0xF000);
  const auto press = [&buttons](bool down, std::uint16_t button) {
    if (down) {
      buttons = static_cast<std::uint16_t>(buttons & ~button);
    }
  };
  press(held.axes[0] <= low, Held::kLeft);
  press(held.axes[0] >= high, Held::kRight);
  press(held.axes[1] <= low, Held::kUp);
  press(held.axes[1] >= high, Held::kDown);
  return buttons;
}

// The triggers of the 3D pad are buttons as well, from more than half of their way on.
std::uint16_t with_triggers(const Held& held) {
  constexpr int kPressed = 145;
  std::uint16_t buttons = held.buttons | Held::kL | Held::kR;
  if (held.axes[2] >= kPressed || held.down(Held::kL)) {
    buttons = static_cast<std::uint16_t>(buttons & ~Held::kL);
  }
  if (held.axes[3] >= kPressed || held.down(Held::kR)) {
    buttons = static_cast<std::uint16_t>(buttons & ~Held::kR);
  }
  return buttons;
}

} // namespace

void Socket::hold(std::size_t place, const Held& held) {
  Held& now = places_[place].held;
  if (places_[place].kind != Peripheral::Mouse) {
    now = held;
    return;
  }
  const int x = now.x + held.x;
  const int y = now.y + held.y;
  now = held;
  now.x = x;
  now.y = y;
}

// The first of a mouse's three bytes, and the way since it was last asked.
std::uint8_t Socket::mouse_flags(Place& place, int& x, int& y) {
  constexpr int kLeast = -256, kMost = 255;
  Held& held = place.held;
  x = std::clamp(held.x, kLeast, kMost);
  y = std::clamp(-held.y, kLeast, kMost);
  const auto bit = [](bool on, unsigned at) { return on ? 1U << at : 0U; };
  const auto flags = static_cast<std::uint8_t>(bit(y != -held.y, 7) | bit(x != held.x, 6) | bit(y < 0, 5) |
                                               bit(x < 0, 4) | bit(held.down(Held::kStart), 3) | bit(held.middle, 2) |
                                               bit(held.right, 1) | bit(held.left, 0));
  held.x = held.y = 0;
  return flags;
}

// A controller's kind and size, then its state.
void Socket::describe(Place& place, std::vector<std::uint8_t>& out) {
  constexpr std::uint8_t kNothing = 0xFF;
  const Held& held = place.held;
  const auto say = [&out](std::uint8_t kind, std::uint16_t buttons, std::initializer_list<std::uint8_t> more) {
    out.push_back(kind);
    out.push_back(static_cast<std::uint8_t>(buttons >> 8));
    out.push_back(static_cast<std::uint8_t>(buttons));
    out.insert(out.end(), more);
  };
  switch (place.kind) {
  case Peripheral::Pad:
    say(0x02, held.buttons, {});
    break;
  case Peripheral::Analog:
    say(0x16, with_triggers(held), {held.axes[0], held.axes[1], held.axes[3], held.axes[2]});
    break;
  case Peripheral::Wheel: {
    constexpr int kLeftFrom = 111, kRightFrom = 143;
    std::uint16_t buttons = held.buttons | Held::kL | Held::kR | Held::kLeft | Held::kRight;
    if (held.axes[0] <= kLeftFrom) {
      buttons = static_cast<std::uint16_t>(buttons & ~Held::kLeft);
    } else if (held.axes[0] >= kRightFrom) {
      buttons = static_cast<std::uint16_t>(buttons & ~Held::kRight);
    }
    say(0x13, static_cast<std::uint16_t>((buttons & 0xFFF8) | 4), {held.axes[0]});
    break;
  }
  case Peripheral::Stick:
  case Peripheral::TwoSticks: {
    constexpr int kLow = 86, kHigh = 170;
    const auto buttons = static_cast<std::uint16_t>((cross_of(held, kLow, kHigh) & 0xFFF8) | 4);
    if (place.kind == Peripheral::Stick) {
      say(0x15, buttons, {held.axes[0], held.axes[1], held.axes[2]});
    } else {
      say(0x19, buttons, {held.axes[0], held.axes[1], held.axes[2], 0, held.axes[3], held.axes[4], held.axes[5]});
    }
    break;
  }
  case Peripheral::Mouse: {
    int x = 0, y = 0;
    const std::uint8_t flags = mouse_flags(place, x, y);
    out.insert(out.end(), {0xE3, flags, static_cast<std::uint8_t>(x), static_cast<std::uint8_t>(y)});
    break;
  }
  default:
    out.push_back(kNothing);
    break;
  }
}

void Socket::report(std::vector<std::uint8_t>& out) {
  constexpr std::uint8_t kBox = 0x16, kOne = 0xF1, kEmpty = 0xF0, kUnknown = 0xA0;
  if (box_) {
    out.push_back(kBox);
    for (Place& place : places_) {
      describe(place, out);
    }
    return;
  }
  Place& place = places_.front();
  if (place.kind == Peripheral::None) {
    out.push_back(kEmpty);
  } else if (place.kind == Peripheral::Gun) {
    out.push_back(kUnknown);
  } else {
    out.push_back(kOne);
    describe(place, out);
  }
}

bool Socket::gun(int& x, int& y) const {
  const Place& place = places_.front();
  if (box_ || place.kind != Peripheral::Gun) {
    return false;
  }
  x = reloading_ ? -1 : place.held.x;
  y = reloading_ ? -1 : place.held.y;
  return true;
}

// The next four bits each time the program turns its request line over; the answer line follows it.
std::uint8_t Socket::hand_over(std::uint8_t value) {
  Place& place = places_.front();
  const bool mouse = place.kind == Peripheral::Mouse;
  const bool request = (value & kRequest) != 0;
  if ((value & kSelect) != 0) {
    at_ = 0;
    echo_ = false;
    return mouse ? static_cast<std::uint8_t>(request ? 0 : kAnswer) : 0xFF;
  }
  if (at_ != 0 && request == echo_) {
    return mouse ? static_cast<std::uint8_t>(echo_ ? kAnswer : 0) : 0xFF;
  }
  if (at_ == 0) {
    std::vector<std::uint8_t> bytes;
    describe(place, bytes);
    if (mouse) {
      nibbles_ = {0xB, 0xF, 0xF};
    } else {
      nibbles_ = {0x1, 0x5};
    }
    for (std::size_t index = 1; index < bytes.size(); ++index) {
      nibbles_.push_back(bytes[index] >> 4);
      nibbles_.push_back(bytes[index] & 15);
    }
    if (!mouse) {
      constexpr std::size_t kLastButtons = 5; // whose lower three bits say that it is one of these
      nibbles_[kLastButtons] = static_cast<std::uint8_t>((nibbles_[kLastButtons] & 8) | 4);
      nibbles_.push_back(0);
      nibbles_.push_back(1);
    }
  }
  echo_ = request;
  const std::uint8_t nibble = nibbles_[at_];
  at_ = static_cast<std::uint8_t>((at_ + 1U) % nibbles_.size());
  return static_cast<std::uint8_t>((echo_ ? kAnswer : 0) | nibble);
}

std::uint8_t Socket::exchange(std::uint8_t outputs, std::uint8_t value, bool latch) {
  constexpr std::uint8_t kNobody = 0xFF;
  Place& place = places_.front();
  if (box_ || place.kind == Peripheral::None) {
    return kNobody;
  }
  outputs &= 0x7F;
  const bool select = (value & kSelect) != 0;
  if (place.kind == Peripheral::Gun) {
    if (outputs == kSelect) {
      return select ? 0x7C : 0x3C;
    }
    if (outputs != 0) {
      return kNobody;
    }
    if (latch) {
      reloading_ = place.held.right;
    }
    const bool sees = place.held.x >= 0 && place.held.y >= 0;
    return static_cast<std::uint8_t>((sees ? 0 : kSelect) | (place.held.down(Held::kStart) ? 0 : kRequest) |
                                     (place.held.left || reloading_ ? 0 : kAnswer) | 0x0C);
  }
  const bool plain = place.kind == Peripheral::Pad || place.kind == Peripheral::Mouse;
  if (outputs == kSelect) {
    if (!plain) {
      return select ? 0x71 : 0x31;
    }
    return select ? 0x74 : 0x35;
  }
  if (outputs != (kSelect | kRequest)) {
    return kNobody;
  }
  if (place.kind != Peripheral::Pad) {
    return hand_over(value);
  }
  const std::uint16_t buttons = place.held.buttons;
  switch (value & (kSelect | kRequest)) {
  case kSelect | kRequest:
    return static_cast<std::uint8_t>(0x74 | (buttons & Held::kL));
  case kRequest:
    return static_cast<std::uint8_t>(0x30 | buttons >> 12);
  case kSelect:
    return static_cast<std::uint8_t>(0x50 | (buttons >> 8 & 15));
  default:
    return static_cast<std::uint8_t>(0x10 | (buttons >> 4 & 15));
  }
}

void Socket::sync_state(emu::StateArchive& archive) {
  archive.section("saturn_socket", 1, [&] {
    for (Place& place : places_) {
      archive.sync("buttons", place.held.buttons);
      archive.sync_array("axes", std::span(place.held.axes));
      archive.sync("x", place.held.x);
      archive.sync("y", place.held.y);
      archive.sync("left", place.held.left);
      archive.sync("middle", place.held.middle);
      archive.sync("right", place.held.right);
    }
    archive.sync_vector("nibbles", nibbles_);
    archive.sync("at", at_);
    archive.sync("echo", echo_);
    archive.sync("reloading", reloading_);
    if (archive.is_reading() && at_ != 0 && at_ >= nibbles_.size()) {
      throw emu::StateError("saturn_socket: no such nibble");
    }
  });
}

} // namespace vitrine::cores::saturn

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atarist/ikbd_protocol.h"

#include <algorithm>

namespace vitrine::cores::atarist {
namespace {

// The bytes a command has after its first; none for those not here.
constexpr int parameters(std::uint8_t command) {
  switch (command) {
  case 0x80: // reset
  case 0x07: // what the mouse's buttons do
  case 0x17: // watch the joysticks
    return 1;
  case 0x0A: // the mouse as cursor keys
  case 0x0B: // its threshold
  case 0x0C: // its scale
  case 0x21: // read memory
  case 0x22: // run a program
    return 2;
  case 0x20:
    return 3; // load memory
  case 0x09:
    return 4; // the mouse's place
  case 0x0E:
    return 5; // set its place
  case 0x19:  // joystick 0 as cursor keys
  case 0x1B:  // set the clock
    return 6;
  default:
    return 0;
  }
}

constexpr std::uint8_t kVersion = 0xF1;
constexpr int kSelfTest = 60; // milliseconds
constexpr std::uint8_t kFire = 0x80;
constexpr std::uint8_t kBreak = 0x80;
constexpr std::uint8_t kUp = 0x48, kDown = 0x50, kLeft = 0x4B, kRight = 0x4D;
constexpr std::uint8_t kLeftButton = 0x74, kRightButton = 0x75;

constexpr std::uint8_t high(int v) { return static_cast<std::uint8_t>(v >> 8); }
constexpr std::uint8_t low(int v) { return static_cast<std::uint8_t>(v); }
constexpr std::uint8_t to_bcd(int v) { return static_cast<std::uint8_t>(v / 10 * 16 + v % 10); }

} // namespace

void IkbdProtocol::reset() {
  const auto clock = clock_; // which goes on through a reset
  const auto millisecond = millisecond_;
  *this = {};
  clock_ = clock;
  millisecond_ = millisecond;
  starting_ = kSelfTest;
}

void IkbdProtocol::send(std::initializer_list<std::uint8_t> bytes) {
  const auto used = static_cast<std::uint8_t>(output_tail_ - output_head_);
  if (used + bytes.size() >= output_.size()) {
    return; // a report is lost whole
  }
  for (const auto b : bytes) {
    output_[output_tail_++] = b;
  }
}

void IkbdProtocol::status(std::initializer_list<std::uint8_t> bytes) {
  std::array<std::uint8_t, 7> packet{};
  std::ranges::copy(bytes, packet.begin());
  send({0xF6, packet[0], packet[1], packet[2], packet[3], packet[4], packet[5], packet[6]});
}

int IkbdProtocol::next_byte() {
  if (paused_) {
    return -1;
  }
  if (output_head_ != output_tail_) {
    return output_[output_head_++];
  }
  // watching the fire button: eight looks to a byte, as fast as the line takes them
  return stick_ == Stick::Fire && starting_ == 0 ? ((joystick_[1] & kFire) != 0 ? 0xFF : 0) : -1;
}

void IkbdProtocol::receive(std::uint8_t byte) {
  if (starting_ > 0) {
    return;
  }
  if (skip_ > 0) {
    --skip_;
    return;
  }
  command_[command_length_++] = byte;
  if (command_length_ > parameters(command_[0])) {
    execute();
    command_length_ = 0;
  }
}

void IkbdProtocol::execute() {
  const auto word = [&](std::size_t at) { return command_[at] << 8 | command_[at + 1]; };
  paused_ = false; // any command ends a pause
  switch (command_[0]) {
  case 0x80:
    if (command_[1] == 1) {
      reset();
    }
    break;
  case 0x07:
    button_action_ = command_[1];
    break;
  case 0x08:
    mouse_ = Mouse::Relative;
    mouse_off_ = false;
    port_ = Port::Mouse;
    moved_ = {};
    break;
  case 0x09:
    mouse_ = Mouse::Absolute;
    mouse_off_ = false;
    port_ = Port::Mouse;
    limit_ = {word(1), word(3)};
    place_ = {};
    moved_ = {};
    break;
  case 0x0A:
    mouse_ = Mouse::Keys;
    mouse_off_ = false;
    port_ = Port::Mouse;
    key_step_ = {std::max<std::uint8_t>(command_[1], 1), std::max<std::uint8_t>(command_[2], 1)};
    moved_ = {};
    break;
  case 0x0B:
    threshold_ = {std::max<std::uint8_t>(command_[1], 1), std::max<std::uint8_t>(command_[2], 1)};
    break;
  case 0x0C:
    scale_ = {std::max<std::uint8_t>(command_[1], 1), std::max<std::uint8_t>(command_[2], 1)};
    break;
  case 0x0D:
    if (mouse_ == Mouse::Absolute) {
      send({0xF7, since_asked_, high(place_[0]), low(place_[0]), high(place_[1]), low(place_[1])});
      since_asked_ = 0;
    }
    break;
  case 0x0E:
    place_ = {word(2), word(4)};
    break;
  case 0x0F:
    bottom_up_ = true;
    break;
  case 0x10:
    bottom_up_ = false;
    break;
  case 0x12:
    mouse_off_ = true;
    port_ = Port::Nobody;
    break;
  case 0x13:
    paused_ = true;
    break;
  case 0x14:
    stick_ = Stick::Events;
    stick_off_ = false;
    port_ = Port::Joystick;
    break;
  case 0x15:
    stick_ = Stick::Asked;
    stick_off_ = false;
    port_ = Port::Joystick;
    break;
  case 0x16:
    if (!stick_off_) {
      send({0xFD, joystick_[0], joystick_[1]});
    }
    break;
  case 0x17:
    stick_ = Stick::Monitor;
    stick_off_ = false;
    port_ = Port::Joystick;
    monitor_ = std::max<int>(command_[1], 1) * 10;
    monitor_left_ = 0;
    break;
  case 0x18:
    stick_ = Stick::Fire;
    stick_off_ = false;
    port_ = Port::Joystick;
    break;
  case 0x19:
    stick_ = Stick::Keys;
    stick_off_ = false;
    port_ = Port::Joystick;
    std::copy_n(command_.begin() + 1, repeat_.size(), repeat_.begin());
    held_ = {};
    break;
  case 0x1A:
    stick_off_ = true;
    break;
  case 0x1B:
    for (std::size_t i = 0; i < clock_.size(); ++i) {
      const auto digits = command_[i + 1];
      if ((digits & 15) < 10 && digits >> 4 < 10) { // anything else leaves that part as it was
        clock_[i] = static_cast<std::uint8_t>((digits >> 4) * 10 + (digits & 15));
      }
    }
    millisecond_ = 0;
    break;
  case 0x1C:
    send({0xFC, to_bcd(clock_[0]), to_bcd(clock_[1]), to_bcd(clock_[2]), to_bcd(clock_[3]), to_bcd(clock_[4]),
          to_bcd(clock_[5])});
    break;
  case 0x20:
    skip_ = command_[3];
    break;
  case 0x21:
    status({0x20});
    break;
  case 0x87:
    status({0x07, button_action_});
    break;
  case 0x88:
  case 0x89:
  case 0x8A:
    if (mouse_ == Mouse::Absolute) {
      status({0x09, high(limit_[0]), low(limit_[0]), high(limit_[1]), low(limit_[1])});
    } else if (mouse_ == Mouse::Keys) {
      status({0x0A, key_step_[0], key_step_[1]});
    } else {
      status({0x08});
    }
    break;
  case 0x8B:
    status({0x0B, threshold_[0], threshold_[1]});
    break;
  case 0x8C:
    status({0x0C, scale_[0], scale_[1]});
    break;
  case 0x8F:
  case 0x90:
    status({static_cast<std::uint8_t>(bottom_up_ ? 0x0F : 0x10)});
    break;
  case 0x92:
    status({static_cast<std::uint8_t>(mouse_off_ ? 0x12 : 0x00)});
    break;
  case 0x94:
  case 0x95:
  case 0x99:
    if (stick_ == Stick::Keys) {
      status({0x19, repeat_[0], repeat_[1], repeat_[2], repeat_[3], repeat_[4], repeat_[5]});
    } else {
      status({static_cast<std::uint8_t>(stick_ == Stick::Asked ? 0x15 : 0x14)});
    }
    break;
  case 0x9A:
    status({static_cast<std::uint8_t>(stick_off_ ? 0x1A : 0x00)});
    break;
  default:
    break; // 11 only ends a pause; the rest is nothing it knows
  }
}

void IkbdProtocol::count_time() {
  constexpr std::array<int, 13> kDays{31, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (++millisecond_ < 1000) {
    return;
  }
  millisecond_ = 0;
  auto& [year, month, day, hour, minute, second] = clock_;
  if (++second < 60) {
    return;
  }
  second = 0;
  if (++minute < 60) {
    return;
  }
  minute = 0;
  if (++hour < 24) {
    return;
  }
  hour = 0;
  if (++day <= kDays[std::min<std::size_t>(month, 12)] + (month == 2 && year % 4 == 0 ? 1 : 0)) {
    return;
  }
  day = 1;
  if (++month <= 12) {
    return;
  }
  month = 1;
  year = static_cast<std::uint8_t>((year + 1) % 100);
}

void IkbdProtocol::poll(const Inputs& now) {
  count_time();
  if (starting_ > 0) {
    if (--starting_ == 0) {
      send({kVersion});
    }
    return;
  }
  for (std::size_t code = 1; code < keys_.size(); ++code) {
    if (keys_[code] != now.keys[code]) {
      keys_[code] = now.keys[code];
      send({static_cast<std::uint8_t>(now.keys[code] ? code : code | kBreak)});
    }
  }
  poll_joysticks(now);
  poll_mouse(now);
}

void IkbdProtocol::poll_mouse(const Inputs& now) {
  if (port_ != Port::Mouse) {
    return;
  }
  const std::array<bool, 2> buttons{now.left, now.right};
  const bool pressed = buttons != buttons_;
  const std::array<int, 2> steps{now.dx, now.dy};
  for (std::size_t i = 0; i < 2; ++i) {
    if (steps[i] != 0 && steps[i] == way_[i]) {
      moved_[i] += i == 1 && bottom_up_ ? -steps[i] : steps[i];
    }
    way_[i] = steps[i] != 0 ? steps[i] : way_[i]; // the first step another way isn't counted
  }
  if ((button_action_ & 4) != 0) {
    for (std::size_t i = 0; i < 2; ++i) {
      if (buttons[i] != buttons_[i]) {
        const std::uint8_t code = i == 0 ? kLeftButton : kRightButton;
        send({static_cast<std::uint8_t>(buttons[i] ? code : code | kBreak)});
      }
    }
  }
  switch (mouse_) {
  case Mouse::Relative: {
    // a report waits for the one before it to have gone, and then has all there was since
    const bool far = std::abs(moved_[0]) >= threshold_[0] || std::abs(moved_[1]) >= threshold_[1];
    const bool report = pressed && (button_action_ & 4) == 0;
    if (report || (far && output_head_ == output_tail_)) {
      const int x = std::clamp(moved_[0], -128, 127), y = std::clamp(moved_[1], -128, 127);
      const int bits = (button_action_ & 4) != 0 ? 0 : (buttons[0] ? 2 : 0) | (buttons[1] ? 1 : 0);
      send({static_cast<std::uint8_t>(0xF8 | bits), low(x), low(y)});
      moved_[0] -= x;
      moved_[1] -= y;
    }
    break;
  }
  case Mouse::Absolute:
    for (std::size_t i = 0; i < 2; ++i) {
      const int units = moved_[i] / scale_[i];
      moved_[i] -= units * scale_[i];
      place_[i] = std::clamp(place_[i] + units, 0, limit_[i]);
      // right down, right up, left down, left up
      if (buttons[i] != buttons_[i]) {
        since_asked_ |= static_cast<std::uint8_t>((buttons[i] ? 1 : 2) << (i == 0 ? 2 : 0));
        if ((button_action_ & (buttons[i] ? 1 : 2)) != 0) {
          send({0xF7, since_asked_, high(place_[0]), low(place_[0]), high(place_[1]), low(place_[1])});
          since_asked_ = 0;
        }
      }
    }
    break;
  case Mouse::Keys:
    for (std::size_t i = 0; i < 2; ++i) {
      if (std::abs(moved_[i]) >= key_step_[i]) {
        const bool less = moved_[i] < 0;
        const std::uint8_t code = i == 0 ? (less ? kLeft : kRight) : (less != bottom_up_ ? kUp : kDown);
        send({code, static_cast<std::uint8_t>(code | kBreak)});
        moved_[i] += less ? key_step_[i] : -key_step_[i];
      }
    }
    break;
  }
  buttons_ = buttons;
}

// The directions, and then the button: two reports if both changed.
void IkbdProtocol::report_joystick(std::size_t port, std::uint8_t now) {
  auto& last = reported_[port];
  for (const std::uint8_t part : {std::uint8_t{0x0F}, kFire}) {
    if (((now ^ last) & part) != 0) {
      last = static_cast<std::uint8_t>((last & ~part) | (now & part));
      send({static_cast<std::uint8_t>(0xFE | port), last});
    }
  }
}

void IkbdProtocol::poll_joysticks(const Inputs& now) {
  auto sticks = now.joystick;
  if (port_ != Port::Joystick) {
    sticks[0] = 0;
  }
  if (port_ == Port::Mouse) {
    sticks[1] &= static_cast<std::uint8_t>(~kFire); // the mouse has both buttons
  }
  const auto before = joystick_;
  joystick_ = sticks;
  if (stick_off_) {
    return;
  }
  switch (stick_) {
  case Stick::Events:
    report_joystick(0, sticks[0]);
    report_joystick(1, sticks[1]);
    break;
  case Stick::Monitor:
    if (--monitor_left_ <= 0) {
      monitor_left_ = monitor_;
      send({static_cast<std::uint8_t>((sticks[0] & kFire) >> 6 | (sticks[1] & kFire) >> 7),
            static_cast<std::uint8_t>((sticks[0] & 15) << 4 | (sticks[1] & 15))});
    }
    break;
  case Stick::Keys:
    poll_joystick_keys();
    if (((sticks[0] ^ before[0]) & kFire) != 0) {
      send({static_cast<std::uint8_t>((sticks[0] & kFire) != 0 ? kLeftButton : kLeftButton | kBreak)});
    }
    break;
  case Stick::Asked:
  case Stick::Fire:
    break;
  }
}

// Joystick 0 as cursor keys: a stroke at once, then one every T tenths of a second until R have passed, then every V.
void IkbdProtocol::poll_joystick_keys() {
  for (std::size_t i = 0; i < 2; ++i) {
    const int way = joystick_[0] >> (i == 0 ? 2 : 0) & 3;
    if (way == 0) {
      held_[i] = 0;
      stroke_[i] = 0;
      continue;
    }
    if (held_[i] == stroke_[i]) {
      const std::uint8_t code = i == 0 ? ((way & 1) != 0 ? kLeft : kRight) : ((way & 1) != 0 ? kUp : kDown);
      send({code, static_cast<std::uint8_t>(code | kBreak)});
      const bool slow = held_[i] < repeat_[i] * 100 && repeat_[2 + i] != 0;
      stroke_[i] += repeat_[slow ? 2 + i : 4 + i] * 100; // no more if that's 0
    }
    ++held_[i];
  }
}

void IkbdProtocol::sync_state(emu::StateArchive& archive) {
  archive.section("ikbd_protocol", 1, [&] {
    archive.sync_array("output", std::span(output_));
    archive.sync("output_head", output_head_);
    archive.sync("output_tail", output_tail_);
    archive.sync_array("command", std::span(command_));
    archive.sync("command_length", command_length_);
    archive.sync("skip", skip_);
    archive.sync("paused", paused_);
    archive.sync("starting", starting_);
    archive.sync("mouse", mouse_);
    archive.sync("stick", stick_);
    archive.sync("port", port_);
    archive.sync("mouse_off", mouse_off_);
    archive.sync("stick_off", stick_off_);
    archive.sync("bottom_up", bottom_up_);
    archive.sync("button_action", button_action_);
    archive.sync_array("threshold", std::span(threshold_));
    archive.sync_array("scale", std::span(scale_));
    archive.sync_array("key_step", std::span(key_step_));
    archive.sync_array("limit", std::span(limit_));
    archive.sync_array("place", std::span(place_));
    archive.sync_array("moved", std::span(moved_));
    archive.sync("since_asked", since_asked_);
    archive.sync_array("buttons", std::span(buttons_));
    archive.sync_array("joystick", std::span(joystick_));
    archive.sync_array("reported", std::span(reported_));
    archive.sync_array("way", std::span(way_));
    archive.sync_array("repeat", std::span(repeat_));
    archive.sync_array("held", std::span(held_));
    archive.sync_array("stroke", std::span(stroke_));
    archive.sync("monitor", monitor_);
    archive.sync("monitor_left", monitor_left_);
    archive.sync_array("keys", std::span(keys_));
    archive.sync_array("clock", std::span(clock_));
    archive.sync("millisecond", millisecond_);
  });
}

} // namespace vitrine::cores::atarist

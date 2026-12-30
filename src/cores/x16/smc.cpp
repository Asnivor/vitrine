// SPDX-License-Identifier: BSD-2-Clause AND GPL-3.0-or-later
// Copyright (c) 2021 Michael Steil
// Derived from: the Commander X16 emulator (github.com/X16Community/x16-emulator) @ 15ebcbbf45,
//               src/smc.c, src/i2c.c, src/keyboard.c
//               and src/mouse.c, 2-clause BSD
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/x16/smc.h"

#include <algorithm>
#include <cstddef>
#include <span>

namespace vitrine::cores::x16 {
namespace {

enum Offset : std::uint8_t {
  kPower = 0x01,
  kResetButton = 0x02,
  kNmiButton = 0x03,
  kActivityLight = 0x05,
  kKey = 0x07,
  kLongPress = 0x09,
  kSetMouseId = 0x20,
  kMousePacket = 0x21,
  kMouseId = 0x22,
  kVersion = 0x30, // and the two after it
  kSetDefault = 0x40,
  kKeyFast = 0x41,
  kMouseFast = 0x42,
  kKeyAndMouse = 0x43
};

constexpr std::array<std::uint8_t, 3> kFirmwareVersion{47, 0, 0}; // what release 49 of the emulator says it is
constexpr std::uint8_t kKeyUp = 0x80;
constexpr int kLightLevel = 128;

} // namespace

void Smc::Queue::add(std::uint8_t value) {
  if (count < kSize - 1) {
    bytes[static_cast<std::size_t>((first + count) % kSize)] = value;
    ++count;
  }
}

std::uint8_t Smc::Queue::take() {
  if (count == 0) {
    return 0;
  }
  const std::uint8_t value = bytes[static_cast<std::size_t>(first)];
  first = (first + 1) % kSize;
  --count;
  return value;
}

void Smc::flush() {
  keys_ = {};
  mouse_ = {};
  packet_at_ = 0;
  key_told_ = false;
  written_ = 0;
  request_ = Request::kNone;
}

void Smc::power_on() {
  *this = Smc();
  offset_ = kKeyFast;
  default_offset_ = kKeyFast;
}

void Smc::start(bool reading) {
  if (!reading) {
    written_ = 0;
  }
}

void Smc::write(std::uint8_t value) {
  ++written_;
  if (written_ == 1) {
    offset_ = value;
  } else {
    command(value);
    offset_ = default_offset_;
    written_ = 0;
  }
}

void Smc::command(std::uint8_t value) {
  switch (offset_) {
  case kPower:
    if (value == 0) {
      request_ = Request::kPowerOff;
    } else if (value == 1) {
      request_ = Request::kPowerCycle;
    }
    break;
  case kResetButton:
    if (value == 0) {
      request_ = Request::kReset;
    }
    break;
  case kNmiButton:
    if (value == 0) {
      request_ = Request::kNmi;
    }
    break;
  case kActivityLight:
    light_ = value >= kLightLevel;
    break;
  case kSetMouseId: // 0 a plain mouse, 3 one with a wheel, 4 one with more buttons
    mouse_id_ = value == 3 || value == 4 ? 3 : 0;
    mouse_ = {};
    packet_at_ = 0;
    break;
  case kSetDefault:
    default_offset_ = value;
    key_told_ = false;
    break;
  default:
    break;
  }
}

std::uint8_t Smc::mouse_byte() {
  if (packet_at_ == 0 && mouse_.count < packet_size()) {
    key_told_ = false;
    return 0; // no whole packet
  }
  ++packet_at_;
  if (packet_at_ == packet_size()) {
    packet_at_ = 0;
    key_told_ = false;
  }
  return mouse_.take();
}

std::uint8_t Smc::read() {
  std::uint8_t value = 0xFF;
  switch (offset_) {
  case kKeyAndMouse:
    if (!key_told_) {
      key_told_ = true;
      polled_ = true;
      value = keys_.take();
    } else {
      value = mouse_byte();
    }
    break;
  case kMouseFast:
  case kMousePacket:
    value = mouse_byte();
    break;
  case kKeyFast:
    key_told_ = false;
    polled_ = true;
    value = keys_.take();
    break;
  case kKey:
    polled_ = true;
    value = keys_.take();
    break;
  case kLongPress: // the power button was not held at the start
    value = 0;
    break;
  case kMouseId:
    value = mouse_id_;
    break;
  case kVersion:
  case kVersion + 1:
  case kVersion + 2:
    value = kFirmwareVersion[static_cast<std::size_t>(offset_ - kVersion)];
    break;
  default:
    break;
  }
  offset_ = default_offset_;
  written_ = 0;
  return value;
}

void Smc::key(std::uint8_t number, bool down) { keys_.add(static_cast<std::uint8_t>(number | (down ? 0 : kKeyUp))); }

void Smc::mouse(int x, int y, std::uint8_t buttons) {
  constexpr int kFurthest = 1024; // what waits doesn't grow for ever while nobody reads
  mouse_x_ = std::clamp(mouse_x_ + x, -kFurthest, kFurthest);
  mouse_y_ = std::clamp(mouse_y_ - y, -kFurthest, kFurthest); // a PS/2 mouse counts upwards
  mouse_buttons_ = buttons;
  while ((mouse_x_ != 0 || mouse_y_ != 0 || mouse_buttons_ != buttons_told_) &&
         mouse_.count < Queue::kSize - packet_size()) {
    const int step_x = std::clamp(mouse_x_, -256, 255);
    const int step_y = std::clamp(mouse_y_, -256, 255);
    mouse_x_ -= step_x;
    mouse_y_ -= step_y;
    mouse_.add(static_cast<std::uint8_t>((step_y < 0 ? 0x20 : 0) | (step_x < 0 ? 0x10 : 0) | 0x08 | mouse_buttons_));
    mouse_.add(static_cast<std::uint8_t>(step_x & 0xFF));
    mouse_.add(static_cast<std::uint8_t>(step_y & 0xFF));
    if (packet_size() == 4) {
      mouse_.add(0); // the wheel, which stays still
    }
    buttons_told_ = mouse_buttons_;
  }
}

Smc::Request Smc::take_request() {
  const Request request = request_;
  request_ = Request::kNone;
  return request;
}

bool Smc::take_polled() {
  const bool polled = polled_;
  polled_ = false;
  return polled;
}

void Smc::sync_state(emu::StateArchive& archive) {
  archive.section("Smc", 1, [&] {
    for (Queue* queue : {&keys_, &mouse_}) {
      archive.sync_array("queue", std::span(queue->bytes));
      archive.sync("first", queue->first);
      archive.sync("count", queue->count);
    }
    archive.sync("mouse_x", mouse_x_);
    archive.sync("mouse_y", mouse_y_);
    archive.sync("mouse_buttons", mouse_buttons_);
    archive.sync("buttons_told", buttons_told_);
    archive.sync("mouse_id", mouse_id_);
    archive.sync("packet_at", packet_at_);
    archive.sync("offset", offset_);
    archive.sync("default_offset", default_offset_);
    archive.sync("written", written_);
    archive.sync("key_told", key_told_);
    archive.sync("light", light_);
    archive.sync("polled", polled_);
    auto request = static_cast<std::uint8_t>(request_);
    archive.sync("request", request);
    request_ = static_cast<Request>(request);
  });
}

} // namespace vitrine::cores::x16

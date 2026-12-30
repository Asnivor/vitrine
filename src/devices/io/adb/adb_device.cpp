// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont, Olivier Galibert
// Derived from: MAME @ db241df3f0
//               src/devices/bus/adb/adbhle.cpp and adbhlemouse.cpp (register 3 and the reports), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/io/adb/adb_device.h"

#include <algorithm>

namespace vitrine::devices {

void AdbDevice::reset() {
  address_ = first_address_;
  handler_ = first_handler_;
  requests_ = true;
  restart();
}

std::optional<AdbDevice::Reply> AdbDevice::talk(int reg) {
  if (reg != 3) {
    return talk_register(reg);
  }
  constexpr int kNoExceptionalEvent = 0x40;
  constexpr int kServiceRequests = 0x20;
  return Reply{static_cast<std::uint8_t>(kNoExceptionalEvent | (requests_ ? kServiceRequests : 0) | address_),
               handler_};
}

// Register 3's low byte is a handler to change to, or one of a few orders to do with the address (Inside Macintosh
// volume V, "Apple Desktop Bus").
void AdbDevice::listen(int reg, Reply data) {
  if (reg != 3) {
    listen_register(reg, data);
    return;
  }
  constexpr std::uint8_t kChangeBoth = 0x00;
  constexpr std::uint8_t kChangeIfActivated = 0xfd;
  constexpr std::uint8_t kChangeAddress = 0xfe;
  constexpr std::uint8_t kSelfTest = 0xff;
  const auto address = static_cast<std::uint8_t>(data[0] & 0x0f);
  switch (data[1]) {
  case kChangeBoth:
    requests_ = (data[0] & 0x20) != 0;
    address_ = address;
    break;
  case kChangeAddress:
    // (it would keep its address if it had just collided with another; there is only one of each kind here)
    address_ = address;
    break;
  case kChangeIfActivated:  // no activator is being held
  case kSelfTest:
    break;
  default:
    if (accepts_handler(data[1])) {
      handler_ = data[1];
    }
    break;
  }
}

void AdbDevice::sync_state(emu::StateArchive& archive) {
  archive.sync("Address", address_);
  archive.sync("Handler", handler_);
  archive.sync("Requests", requests_);
  sync_report(archive);
}

// ---- the mouse ----

namespace {
constexpr int kFarthest = 4096;  // more than any screen's width
}

void AdbMouse::move(int x, int y) {
  x_ = std::clamp(x_ + x, -kFarthest, kFarthest);
  y_ = std::clamp(y_ + y, -kFarthest, kFarthest);
}

void AdbMouse::set_button(bool down) { button_ = down; }

std::optional<AdbDevice::Reply> AdbMouse::talk_register(int reg) {
  if (reg != 0 || !has_report()) {
    return std::nullopt;
  }
  const int y = std::clamp(y_, -64, 63);
  const int x = std::clamp(x_, -64, 63);
  y_ -= y;
  x_ -= x;
  reported_button_ = button_;
  return Reply{static_cast<std::uint8_t>((button_ ? 0 : 0x80) | (y & 0x7f)),
               static_cast<std::uint8_t>(0x80 | (x & 0x7f))};
}

void AdbMouse::clear() {
  x_ = 0;
  y_ = 0;
  reported_button_ = button_;
}

void AdbMouse::sync_report(emu::StateArchive& archive) {
  archive.sync("X", x_);
  archive.sync("Y", y_);
  archive.sync("Button", button_);
  archive.sync("ReportedButton", reported_button_);
}

// ---- the keyboard ----

void AdbKeyboard::note(std::size_t code, bool down) {
  constexpr unsigned kReleased = 0x80;
  if (down != keys_[code] && count_ < kQueue) {
    keys_[code] = down;
    queue_[(first_ + count_) % kQueue] = static_cast<std::uint8_t>(code | (down ? 0u : kReleased));
    ++count_;
  }
}

// A modifier that goes down along with a key counts as before it, and one that comes up with it as after.
void AdbKeyboard::set_keys(const Keys& keys) {
  for (std::size_t code = kControl; code <= kOption; ++code) {
    if (keys[code]) {
      note(code, true);
    }
  }
  for (std::size_t code = 0; code < keys.size(); ++code) {
    if (code < kControl || code > kOption) {
      note(code, keys[code]);
    }
  }
  for (std::size_t code = kControl; code <= kOption; ++code) {
    note(code, keys[code]);
  }
}

std::uint8_t AdbKeyboard::take() {
  constexpr std::uint8_t kNoKey = 0xff;
  if (count_ == 0) {
    return kNoKey;
  }
  const std::uint8_t code = queue_[first_];
  first_ = static_cast<std::uint32_t>((first_ + 1) % kQueue);
  --count_;
  return code;
}

std::optional<AdbDevice::Reply> AdbKeyboard::talk_register(int reg) {
  if (reg == 0) {
    if (count_ == 0) {
      return std::nullopt;
    }
    const std::uint8_t first = take();
    return Reply{first, take()};
  }
  if (reg == 2) {
    // the keys held, a 0 for each, and the lights
    const int held = (keys_[kDelete] ? 0x40 : 0) | (keys_[kCapsLock] ? 0x20 : 0) | (keys_[kControl] ? 0x08 : 0) |
                     (keys_[kShift] ? 0x04 : 0) | (keys_[kOption] ? 0x02 : 0) | (keys_[kCommand] ? 0x01 : 0);
    return Reply{static_cast<std::uint8_t>(~held), static_cast<std::uint8_t>(0xf8 | lights_)};
  }
  return std::nullopt;
}

void AdbKeyboard::listen_register(int reg, Reply data) {
  if (reg == 2) {
    lights_ = data[1] & 7;
  }
}

void AdbKeyboard::clear() {
  first_ = 0;
  count_ = 0;
}

// Keys that are still held count as pressed again: the Macintosh Classic looks for four of them after its reset.
void AdbKeyboard::restart() {
  clear();
  keys_ = {};
}

void AdbKeyboard::sync_report(emu::StateArchive& archive) {
  archive.sync_array("Keys", std::span(keys_));
  archive.sync_array("Queue", std::span(queue_));
  archive.sync("First", first_);
  archive.sync("Count", count_);
  archive.sync("Lights", lights_);
}

} // namespace vitrine::devices

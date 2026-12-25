// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// Texas Instruments' Hexbus (also the Intelligent Peripheral Bus): four data lines, HSK (handshake) and BAV (bus
// available), which each device pulls low or leaves alone. A byte goes as two halves, the lower first. The sender pulls
// HSK with each half, every device holds HSK until it has taken it, and BAV is low for a whole message and its answer.
class Hexbus {
public:
  // What a device does to the lines, or what they are: the data as they read (15 when nobody pulls), and whether the
  // two others are pulled low.
  struct Lines {
    std::uint8_t data = 15;
    bool available = false;
    bool handshake = false;
    bool operator==(const Lines&) const = default;
  };
  class Listener {
  public:
    virtual ~Listener() = default;
    // Another device has changed the handshake or the available line.
    virtual void hexbus_changed(const Lines& lines) = 0;
  };

  // The devices' numbers are the caller's to choose.
  static constexpr std::size_t kDevices = 4;
  void connect(std::size_t device, Listener& listener) { listeners_[device] = &listener; }

  [[nodiscard]] Lines lines() const {
    Lines result;
    for (const Lines& own : own_) {
      result.data &= own.data;
      result.available |= own.available;
      result.handshake |= own.handshake;
    }
    return result;
  }
  void drive(std::size_t device, const Lines& own) {
    const Lines before = lines();
    own_[device] = own;
    const Lines after = lines();
    if (before.available == after.available && before.handshake == after.handshake) {
      return;
    }
    for (std::size_t other = 0; other < kDevices; ++other) {
      if (other != device && listeners_[other] != nullptr) {
        listeners_[other]->hexbus_changed(after);
      }
    }
  }
  // Puts a device's lines back from a state, and tells nobody.
  void restore(std::size_t device, const Lines& own) { own_[device] = own; }

private:
  std::array<Lines, kDevices> own_{};
  std::array<Listener*, kDevices> listeners_{};
};

} // namespace vitrine::devices

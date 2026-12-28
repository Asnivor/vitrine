// SPDX-License-Identifier: LGPL-3.0-or-later
// Copyright (C) UKNCBTL contributors
// Derived from: UKNCBTL @ 0c3e44a468 emulator/emubase/Board.cpp (the channels) and Processor.cpp (the list of vectors)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::uknc {

// The vectored interrupts waiting for one of the processors. The lower number goes first.
class VectorRequests {
public:
  static constexpr std::size_t kNumbers = 11; // 1 to 10

  void raise(std::size_t number, std::uint16_t vector) { vectors_[number] = vector; }
  void withdraw(std::size_t number) { vectors_[number] = 0; }
  [[nodiscard]] bool waits(std::size_t number) const { return vectors_[number] != 0; }
  [[nodiscard]] bool any() const {
    for (const std::uint16_t vector : vectors_) {
      if (vector != 0) {
        return true;
      }
    }
    return false;
  }
  std::uint16_t take() {
    for (std::uint16_t& vector : vectors_) {
      if (vector != 0) {
        const std::uint16_t taken = vector;
        vector = 0;
        return taken;
      }
    }
    return 0;
  }
  void clear() { vectors_.fill(0); }

  void sync_state(emu::StateArchive& archive, const char* name) {
    archive.section(name, 1, [&] { archive.sync_array("vectors", std::span(vectors_)); });
  }

private:
  std::array<std::uint16_t, kNumbers> vectors_{};
};

// One side of a channel: whether it can go on (a byte has come, or the last one has been taken), and its interrupt.
class ChannelEnd {
public:
  ChannelEnd(VectorRequests& requests, std::size_t number, std::uint16_t vector)
      : requests_(requests), number_(number), vector_(vector) {}

  [[nodiscard]] bool ready() const { return ready_; }
  [[nodiscard]] bool enabled() const { return enabled_; }

  // The other side did its part.
  void now_ready() {
    const bool before = ready_;
    ready_ = true;
    if (enabled_ && !before) {
      raise();
    }
  }
  // This side read or wrote the data.
  void served() {
    ready_ = false;
    armed_ = true;
    requests_.withdraw(number_);
  }
  // `rearms`: disabling always lets the next enabling interrupt again, even after the interrupt was taken.
  void enable(bool on, bool rearms = false) {
    const bool before = enabled_;
    enabled_ = on;
    if (!on) {
      if (rearms || requests_.waits(number_)) {
        armed_ = true;
      }
      requests_.withdraw(number_);
    } else if (ready_ && !before && armed_) {
      raise();
    }
  }
  // The reset line of this side's processor, and of the other's.
  void reset(bool ready) {
    enabled_ = false;
    other_reset(ready);
  }
  void other_reset(bool ready) {
    ready_ = ready;
    armed_ = true;
    requests_.withdraw(number_);
    if (enabled_ && ready_) {
      raise();
    }
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("channel_end", 1, [&] {
      archive.sync("ready", ready_);
      archive.sync("enabled", enabled_);
      archive.sync("armed", armed_);
    });
  }

private:
  void raise() {
    armed_ = false;
    requests_.raise(number_, vector_);
  }

  VectorRequests& requests_;
  std::size_t number_;
  std::uint16_t vector_;
  bool ready_ = false;
  bool enabled_ = false;
  bool armed_ = true; // no interrupt has been given yet for the byte there
};

// A byte on its way from one processor to the other.
struct Channel {
  ChannelEnd sender;
  ChannelEnd receiver;
  std::uint8_t data = 0;

  void write(std::uint8_t value) {
    data = value;
    sender.served();
    receiver.now_ready();
  }
  std::uint8_t read() {
    receiver.served();
    sender.now_ready();
    return data;
  }
  void reset_by_sender() {
    sender.reset(true);
    receiver.other_reset(false);
  }
  void reset_by_receiver() {
    receiver.reset(false);
    sender.other_reset(true);
  }
  void sync_state(emu::StateArchive& archive) {
    archive.section("channel", 1, [&] {
      sender.sync_state(archive);
      receiver.sync_state(archive);
      archive.sync("data", data);
    });
  }
};

// The five channels between the central processor and the peripheral one: two each way for bytes, and a third to the
// peripheral processor that carries the calls of its services. The central processor sees each as the registers of a
// PDP-11's serial line, the peripheral one all of them in two status registers.
class Channels {
public:
  Channels(VectorRequests& central, VectorRequests& peripheral)
      : to_central_{{{{peripheral, 6, 0324}, {central, 1, 0060}}, {{peripheral, 8, 0334}, {central, 3, 0460}}}},
        to_peripheral_{{{{central, 2, 0064}, {peripheral, 5, 0320}},
                        {{central, 4, 0464}, {peripheral, 7, 0330}},
                        {{central, 5, 0474}, {peripheral, 9, 0340}}}},
        peripheral_(peripheral) {}

  static constexpr std::size_t kToCentral = 2;
  static constexpr std::size_t kToPeripheral = 3;

  [[nodiscard]] Channel& to_central(std::size_t number) { return to_central_[number]; }
  [[nodiscard]] Channel& to_peripheral(std::size_t number) { return to_peripheral_[number]; }

  // ---- the central processor's status registers ----
  [[nodiscard]] static std::uint16_t status(const ChannelEnd& end) {
    return static_cast<std::uint16_t>((end.ready() ? kReady : 0) | (end.enabled() ? kEnable : 0));
  }
  static void write_status(ChannelEnd& end, std::uint16_t value, bool first_channel) {
    end.enable((value & kEnable) != 0, first_channel);
  }

  // ---- the peripheral processor's ----
  [[nodiscard]] std::uint16_t receiver_status() const { // 177066
    int value = reset_enabled_ ? kEnable : 0;
    for (std::size_t number = 0; number < kToPeripheral; ++number) {
      const ChannelEnd& end = to_peripheral_[number].receiver;
      value |= ((end.enabled() ? 1 : 0) | (end.ready() ? 010 : 0)) << number;
    }
    return static_cast<std::uint16_t>(value);
  }
  void write_receiver_status(std::uint16_t value) {
    reset_enabled_ = (value & kEnable) != 0;
    for (std::size_t number = 0; number < kToPeripheral; ++number) {
      to_peripheral_[number].receiver.enable(((value >> number) & 1) != 0);
    }
  }
  [[nodiscard]] std::uint16_t sender_status() const { // 177076
    int value = first_disabled_ ? kFirstDisabled : 0;
    for (std::size_t number = 0; number < kToCentral; ++number) {
      const ChannelEnd& end = to_central_[number].sender;
      value |= ((end.enabled() ? 1 : 0) | (end.ready() ? 010 : 0)) << number;
    }
    return static_cast<std::uint16_t>(value);
  }
  void write_sender_status(std::uint16_t value) {
    first_disabled_ = (value & kFirstDisabled) != 0;
    for (std::size_t number = 0; number < kToCentral; ++number) {
      to_central_[number].sender.enable(((value >> number) & 1) != 0);
    }
  }

  // ---- the reset lines ----
  void reset_by_central() {
    for (Channel& channel : to_central_) {
      channel.reset_by_receiver();
    }
    for (Channel& channel : to_peripheral_) {
      channel.reset_by_sender();
    }
    if (reset_enabled_) {
      peripheral_.raise(kResetNumber, kResetVector);
    }
  }
  void reset_by_peripheral() {
    for (Channel& channel : to_peripheral_) {
      channel.reset_by_receiver();
    }
    for (Channel& channel : to_central_) {
      channel.reset_by_sender();
    }
    reset_enabled_ = false;
    peripheral_.withdraw(kResetNumber);
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("channels", 1, [&] {
      for (Channel& channel : to_central_) {
        channel.sync_state(archive);
      }
      for (Channel& channel : to_peripheral_) {
        channel.sync_state(archive);
      }
      archive.sync("reset_enabled", reset_enabled_);
      archive.sync("first_disabled", first_disabled_);
    });
  }

private:
  static constexpr int kReady = 0200;
  static constexpr int kEnable = 0100;
  static constexpr int kFirstDisabled = 0004; // only kept: what it stops is not known
  static constexpr std::size_t kResetNumber = 4;
  static constexpr std::uint16_t kResetVector = 0314;

  std::array<Channel, kToCentral> to_central_;
  std::array<Channel, kToPeripheral> to_peripheral_;
  VectorRequests& peripheral_;
  bool reset_enabled_ = false; // the central processor's RESET interrupts the peripheral one
  bool first_disabled_ = false;
};

} // namespace vitrine::cores::uknc

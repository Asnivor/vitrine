// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/scn2661/scn2661.h"

#include <cstddef>
#include <span>

namespace vitrine::devices {

void Scn2661::reset() {
  modes_ = {};
  command_ = 0;
  second_mode_ = false;
  holding_full_ = false;
  shift_left_ = 0;
  emptied_ = false;
  received_full_ = false;
  overrun_ = false;
  sent_.reset();
}

std::uint8_t Scn2661::status() const {
  constexpr int kTransmitterReady = 0x01;
  constexpr int kReceiverReady = 0x02;
  constexpr int kEmptied = 0x04;
  constexpr int kOverrun = 0x10;
  constexpr int kCarrierAndSet = 0xC0; // DCD and DSR: something is at the other end
  return static_cast<std::uint8_t>(kCarrierAndSet | (transmitter_ready() ? kTransmitterReady : 0) |
                                   (received_full_ ? kReceiverReady : 0) | (emptied_ ? kEmptied : 0) |
                                   (overrun_ ? kOverrun : 0));
}

std::uint8_t Scn2661::read(int reg) {
  switch (reg & 3) {
  case 0: received_full_ = false; return received_;
  case 1: {
    const std::uint8_t value = status();
    emptied_ = false;
    return value;
  }
  case 2: {
    const std::uint8_t value = modes_[second_mode_ ? 1 : 0];
    second_mode_ = !second_mode_;
    return value;
  }
  default: second_mode_ = false; return command_;
  }
}

void Scn2661::write(int reg, std::uint8_t value) {
  switch (reg & 3) {
  case 0:
    holding_ = value;
    holding_full_ = true;
    emptied_ = false;
    start_character();
    break;
  case 1: break; // the synchronous modes' characters
  case 2:
    modes_[second_mode_ ? 1 : 0] = value;
    second_mode_ = !second_mode_;
    break;
  default:
    command_ = value & static_cast<std::uint8_t>(~kResetErrors);
    if ((value & kResetErrors) != 0) {
      overrun_ = false;
    }
    if ((command_ & kReceives) == 0) {
      received_full_ = false;
      overrun_ = false;
    }
    start_character();
    break;
  }
}

int Scn2661::character_clocks() const {
  // BRCLK's clocks in a bit for each of rate set B's speeds: 45.5 to 38400.
  constexpr std::array<std::int32_t, 16> kBitClocks = {108'026, 98'304, 65'536, 44'684, 36'545, 32'768, 16'384, 8'192,
                                                       4'096,   2'731,  2'458,  2'048,  1'024,  512,    256,    128};
  constexpr int kHasParity = 0x10;
  const int half_stops = (modes_[0] >> 6) == 0 ? 2 : (modes_[0] >> 6) + 1;
  const int bits = 1 + 5 + (modes_[0] >> 2 & 3) + ((modes_[0] & kHasParity) != 0 ? 1 : 0);
  return kBitClocks[static_cast<std::size_t>(modes_[1] & 15)] * (bits * 2 + half_stops) / 2;
}

void Scn2661::start_character() {
  if (shift_left_ == 0 && holding_full_ && (command_ & kTransmits) != 0) {
    shifting_ = holding_;
    holding_full_ = false;
    shift_left_ = character_clocks();
  }
}

void Scn2661::clock(int clocks) {
  while (shift_left_ > 0 && clocks >= shift_left_) {
    clocks -= shift_left_;
    shift_left_ = 0;
    if (loops_back()) {
      receive(shifting_);
    } else {
      sent_ = shifting_;
    }
    start_character();
    emptied_ = shift_left_ == 0;
  }
  if (shift_left_ > 0) {
    shift_left_ -= clocks;
  }
}

std::optional<std::uint8_t> Scn2661::take_sent() {
  const auto sent = sent_;
  sent_.reset();
  return sent;
}

void Scn2661::receive(std::uint8_t value) {
  if ((command_ & kReceives) == 0) {
    return;
  }
  overrun_ = overrun_ || received_full_;
  received_ = value;
  received_full_ = true;
}

void Scn2661::sync_state(emu::StateArchive& archive) {
  archive.section("Scn2661", 1, [&] {
    archive.sync_array("modes", std::span(modes_));
    archive.sync("command", command_);
    archive.sync("second_mode", second_mode_);
    archive.sync("holding", holding_);
    archive.sync("holding_full", holding_full_);
    archive.sync("shifting", shifting_);
    archive.sync("shift_left", shift_left_);
    archive.sync("emptied", emptied_);
    archive.sync("received", received_);
    archive.sync("received_full", received_full_);
    archive.sync("overrun", overrun_);
    bool has_sent = sent_.has_value();
    std::uint8_t sent = sent_.value_or(0);
    archive.sync("has_sent", has_sent);
    archive.sync("sent", sent);
    if (archive.is_reading()) {
      sent_ = has_sent ? std::optional(sent) : std::nullopt;
    }
  });
}

} // namespace vitrine::devices

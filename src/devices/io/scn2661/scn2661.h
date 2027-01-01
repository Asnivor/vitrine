// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <optional>

namespace vitrine::devices {

// Signetics' 2661, the "enhanced programmable communications interface": a serial port with its own baud rate generator.
// Its asynchronous modes, a whole character at a time, for the part with rate set B. Written from Signetics' data sheet.
class Scn2661 {
public:
  // The BRCLK pin's clock that gives rate set B its exact speeds.
  static constexpr int kClockHz = 4'915'200;

  void reset();

  // A1 and A0: data, status (or the synchronous modes' characters), the two mode registers in turn, command.
  std::uint8_t read(int reg);
  void write(int reg, std::uint8_t value);

  // BRCLK's clocks.
  void clock(int clocks);

  // The character whose last bit has gone out since the last call.
  std::optional<std::uint8_t> take_sent();
  void receive(std::uint8_t value);

  // The pins, true while active.
  [[nodiscard]] bool transmitter_ready() const { return (command_ & kTransmits) != 0 && !holding_full_; }
  [[nodiscard]] bool receiver_ready() const { return received_full_; }
  [[nodiscard]] bool receiver_on() const { return (command_ & kReceives) != 0; }
  [[nodiscard]] bool request_to_send() const { return (command_ & kRequestToSend) != 0; }
  [[nodiscard]] bool data_terminal_ready() const { return (command_ & kTerminalReady) != 0; }
  [[nodiscard]] int character_clocks() const;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kTransmits = 0x01;
  static constexpr int kTerminalReady = 0x02;
  static constexpr int kReceives = 0x04;
  static constexpr int kResetErrors = 0x10;
  static constexpr int kRequestToSend = 0x20;

  [[nodiscard]] std::uint8_t status() const;
  [[nodiscard]] bool loops_back() const { return (command_ >> 6) == 2; }
  void start_character();

  std::array<std::uint8_t, 2> modes_{};
  std::uint8_t command_ = 0;
  bool second_mode_ = false; // the next access is to it
  std::uint8_t holding_ = 0;
  bool holding_full_ = false;
  std::uint8_t shifting_ = 0;
  std::int32_t shift_left_ = 0; // clocks until the character has gone, or 0
  bool emptied_ = false;        // the transmitter has run out of characters
  std::uint8_t received_ = 0;
  bool received_full_ = false;
  bool overrun_ = false;
  std::optional<std::uint8_t> sent_;
};

} // namespace vitrine::devices

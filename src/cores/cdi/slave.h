// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/philips/cdislavehle.cpp, cdislavehle.h, Copyright (c) Ryan Holtz

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>

namespace vitrine::cores::cdi {

// The players' second processor, a 68HC05 called the "slave", by what it does and not by its program: it reads the
// pointing device, sets the volume, asks the drive about the disc and writes on the front's display. The 68070 talks
// with it over four channels of a byte each.
class Slave {
public:
  // What the machine has to do after a write.
  enum class Request : std::uint8_t { None, Mute, Unmute, Attenuate, Reset };
  enum class Disc : std::uint8_t { None = 0, Sound = 1, Data = 2 };

  static constexpr int kPollsInSecond = 60;
  static constexpr int kButtons = 2;

  Slave(int clock_hz, bool is_ntsc) : clock_hz_(clock_hz), is_ntsc_(is_ntsc) {}

  void reset();
  void run(int cycles);
  void set_disc(Disc disc) { disc_ = disc; }

  // The pointing device, `kPollsInSecond` times in a second: how far it has moved, in the finest dots, and its buttons.
  void poll(int right, int down, unsigned buttons);

  [[nodiscard]] std::uint8_t read(std::size_t channel);
  [[nodiscard]] std::uint8_t peek(std::size_t channel) const;
  Request write(std::size_t channel, std::uint8_t value);

  [[nodiscard]] bool interrupt() const { return interrupt_; }
  // For Request::Attenuate: left to left, left to right, right to right, right to left.
  [[nodiscard]] std::array<std::uint8_t, 4> attenuation() const;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kChannels = 4;
  static constexpr std::size_t kLongest = 17; // a command: one byte and the 16 of the display

  struct Answer {
    std::array<std::uint8_t, 4> bytes{};
    std::uint8_t at = 0;
    std::uint8_t left = 0;
    std::uint8_t command = 0;
  };

  void answer(std::size_t channel, std::initializer_list<std::uint8_t> bytes, std::uint8_t command,
              std::optional<int> delay);
  void forget_command();
  void place_pointer();
  Request sound_command();
  void ask();

  const int clock_hz_;
  const bool is_ntsc_;
  Disc disc_ = Disc::None;

  std::array<Answer, kChannels> answers_{};
  bool interrupt_ = false;
  int interrupt_left_ = 0; // cycles until it comes, 0 for none on its way

  std::array<std::uint8_t, kLongest> command_{};
  std::uint8_t received_ = 0;
  std::uint8_t wanted_ = 0; // bytes of the command, 0 while it isn't known

  std::int32_t x_ = 0;
  std::int32_t y_ = 0;
  std::uint8_t buttons_ = 0;
  bool has_told_ = false;
};

} // namespace vitrine::cores::cdi

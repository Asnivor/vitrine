// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Olivier Galibert
// Derived from: MAME @ db241df3f0 src/devices/sound/votrax.h
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. A plain class on its clock, whose filters
// count in whole numbers.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace vitrine::devices {

// Votrax's SC-01-A, which speaks phonemes: 64 of them, each with its length and the frequencies and strengths that the
// sound moves to. A buzz and a noise go through filters of switched capacitors, whose values are those on the die.
class Sc01a {
public:
  static constexpr std::size_t kRomSize = 512;
  static constexpr int kSampleClocks = 18;
  static constexpr int kPhonemes = 64;

  // `rom`: the phonemes, eight bytes each, the lowest first. `clock_hz` is what the RC pin runs at.
  Sc01a(std::span<const std::uint8_t> rom, int clock_hz);

  void power_on();
  // The strobe with a phoneme on the pins. It counts a little later.
  void write(std::uint8_t phoneme);
  void set_inflection(std::uint8_t level) { inflection_ = level & 3; }
  void run(int clocks);

  // The A/R pin: the chip wants the next phoneme.
  [[nodiscard]] bool request() const { return request_; }
  // The output pin, in steps of a 32,767th; it can go past one.
  [[nodiscard]] int sample() const { return output_; }

  void sync_state(emu::StateArchive& archive);

private:
  using Value = std::int64_t; // kOne is 1
  template <std::size_t Inputs, std::size_t Outputs>
  struct Filter {
    std::array<Value, Inputs> in{};
    std::array<Value, Outputs> out{}; // for the outputs before
  };
  using Resonator = Filter<4, 3>;
  using Injection = Filter<2, 1>;
  using Shaper = Filter<3, 2>;
  using LowPass = Filter<1, 1>;
  struct Tables;

  // What a phoneme's word in the ROM says.
  struct Phoneme {
    std::uint8_t duration = 0;    // of a tick, in 5 kHz
    std::uint8_t noise_delay = 0; // in ticks, of 16
    std::uint8_t voice_delay = 0; // the same
    std::uint8_t noise = 0;       // the strength
    std::uint8_t noise_path = 0;  // how much of it goes through the second filter
    std::uint8_t voice = 0;       // the strength
    std::uint8_t first = 0;       // the filters' frequencies
    std::uint8_t second = 0;
    std::uint8_t second_width = 0;
    std::uint8_t third = 0;
    bool closure = false; // it ends in silence
    bool pause = false;
  };
  // Those that move slowly, in sixteenths, and what the filters have of them.
  struct Levels {
    std::uint8_t noise = 0;
    std::uint8_t noise_path = 0;
    std::uint8_t voice = 0;
    std::uint8_t first = 0;
    std::uint8_t second = 0;
    std::uint8_t second_width = 0;
    std::uint8_t third = 0;
  };

  void commit_phoneme();
  void timer_over();
  void update();
  void commit_filters();
  void make_sample();
  static void sync_levels(emu::StateArchive& archive, Levels& levels);

  std::array<std::uint8_t, kRomSize> rom_{};
  std::shared_ptr<const Tables> tables_;

  std::uint8_t phoneme_ = 0x3F;
  std::uint8_t inflection_ = 0;
  bool request_ = true;
  bool commits_ = false;    // what the timer is for: a new phoneme, or the end of one
  std::int32_t timer_ = 0;  // clocks; 0: it stands
  std::int32_t clocks_ = 0; // of this sample
  bool odd_ = false;

  Phoneme now_;
  Levels moving_;
  Levels filters_;
  std::uint16_t phoneme_clock_ = 0;
  std::uint8_t ticks_ = 0;
  std::uint8_t pitch_ = 0;
  std::uint8_t closure_ = 0;
  std::uint8_t divider_ = 0;
  bool closed_ = true;
  std::uint16_t noise_ = 0;
  bool noise_bit_ = false;

  // What went into and came out of each filter before, the last first.
  std::array<Value, 4> voice_1_{};
  std::array<Value, 4> voice_2_{};
  std::array<Value, 4> voice_3_{};
  std::array<Value, 3> noise_1_{};
  std::array<Value, 3> noise_2_{};
  std::array<Value, 2> noise_3_{};
  std::array<Value, 2> noise_4_{};
  std::array<Value, 4> both_1_{};
  std::array<Value, 4> both_2_{};
  std::array<Value, 4> both_3_{};
  std::array<Value, 4> both_4_{};
  std::array<Value, 1> both_5_{};
  std::array<Value, 1> both_6_{};
  std::int32_t output_ = 0;
};

} // namespace vitrine::devices

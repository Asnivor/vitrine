// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) superctr, Valley Bell
// Derived from: MAME @ db241df3f0 src/devices/sound/qsoundhle.h
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Capcom's QSound chip, the DL-1425: AT&T's DSP16A with a program of its own, which plays sixteen voices of 8-bit
// samples and three of ADPCM and places them round the listener, with an echo. superctr and Valley Bell wrote down what
// the program does; its tables come from the chip's ROM.
//
// The machine calls run_sample() at 24038 Hz: the program takes 1248 cycles of the DSP, which has 30 MHz.
class QSound {
public:
  static constexpr std::size_t kRomSize = 0x6000; // the tables of 4K words, low byte first, and the program after them

  QSound();

  // Without its ROM the chip answers and plays nothing.
  void set_rom(std::span<const std::uint8_t> rom);
  void set_samples(std::span<const std::uint8_t> samples) { samples_ = samples; }

  void reset();
  // 0 and 1 are the word, the upper byte first, and 2 the register that it goes to.
  void write(unsigned offset, std::uint8_t value);
  [[nodiscard]] std::uint8_t status() const { return ready_ ? 0x80 : 0x00; }

  void run_sample();
  [[nodiscard]] int left() const { return out_[0]; }
  [[nodiscard]] int right() const { return out_[1]; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kVoices = 16;
  static constexpr std::size_t kAdpcmVoices = 3;
  static constexpr std::size_t kTaps = 95;
  static constexpr std::size_t kDelay = 51;
  static constexpr std::size_t kEcho = 1024;

  // Where the DSP's program is, as addresses in it.
  enum State : std::uint16_t {
    kBoot = 0x000,
    kInit1 = 0x288,
    kInit2 = 0x61A,
    kRefresh1 = 0x039,
    kRefresh2 = 0x04F,
    kNormal1 = 0x314,
    kNormal2 = 0x6B2,
  };

  struct Voice {
    std::uint16_t bank = 0;
    std::int16_t address = 0;
    std::uint16_t phase = 0;
    std::uint16_t rate = 0; // 1000h is one sample a sample
    std::int16_t loop_length = 0;
    std::int16_t end = 0;
    std::int16_t volume = 0;
    std::int16_t echo = 0;
  };
  struct AdpcmVoice {
    std::uint16_t start = 0;
    std::uint16_t end = 0;
    std::uint16_t bank = 0;
    std::int16_t volume = 0;
    std::uint16_t flag = 0; // set to begin
    std::int16_t current_volume = 0;
    std::int16_t step = 0;
    std::uint16_t address = 0;
  };
  struct Filter {
    std::uint16_t table = 0;
    std::uint16_t taps = 0;
    std::uint16_t position = 0;
    std::array<std::int16_t, kTaps> factors{};
    std::array<std::int16_t, kTaps> line{};

    std::int32_t apply(std::int16_t input);
  };
  struct Delay {
    std::int16_t delay = 0;
    std::int16_t volume = 0;
    std::uint16_t write_at = 0;
    std::uint16_t read_at = 0;
    std::array<std::int16_t, kDelay> line{};

    std::int32_t apply(std::int32_t input);
    void place();
  };
  struct Echo {
    std::uint16_t end = 0;
    std::int16_t feedback = 0;
    std::int16_t length = 0;
    std::int16_t last = 0;
    std::uint16_t position = 0;
    std::array<std::int16_t, kEcho> line{};

    std::int16_t apply(std::int32_t input);
  };

  [[nodiscard]] std::int16_t table(unsigned address) const { return tables_[address & 0xFFF]; }
  [[nodiscard]] std::int16_t read_sample(std::uint16_t bank, std::uint16_t address) const;
  void write_register(unsigned number, std::uint16_t value);
  void initialise();
  void refresh_filters(bool second);
  void play();
  std::int16_t play_voice(Voice& voice, std::uint32_t& echo) const;
  std::int16_t play_adpcm(AdpcmVoice& voice, std::int16_t current, bool second) const;

  std::vector<std::int16_t> tables_;
  std::span<const std::uint8_t> samples_;

  std::array<Voice, kVoices> voices_{};
  std::array<AdpcmVoice, kAdpcmVoices> adpcm_{};
  std::array<std::uint16_t, kVoices + kAdpcmVoices> pan_{};
  std::array<std::int16_t, kVoices + kAdpcmVoices> output_{};
  Echo echo_;
  std::array<Filter, 2> filters_{};
  std::array<Filter, 2> dry_filters_{}; // the second program's
  std::array<Delay, 2> wet_{};
  std::array<Delay, 2> dry_{};
  std::array<std::int16_t, 2> out_{};
  std::uint16_t latch_ = 0;
  std::uint16_t state_ = kBoot;
  std::uint16_t next_state_ = kBoot;
  std::uint16_t place_delays_ = 0;
  int counter_ = 0;
  bool ready_ = false;
};

} // namespace vitrine::devices

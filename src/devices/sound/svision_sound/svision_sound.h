// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstdint>

namespace vitrine::devices {

// The Watara Supervision's sound: a square wave on the right, another on the left, noise, and samples of four
// bits that the chip fetches from the bus by itself. Noise and samples go to either side or both. Each side has one
// four-bit converter: the chip adds its channels together and cuts the sum at 15.
//
// Time is the machine's 4 MHz clock. The machine calls tick() for every clock, after any register write of that
// clock, and every change of level goes to the synthesiser as a band-limited step. length_tick() is the overflow of
// the machine's 16-bit prescaler, every 65,536 clocks, which counts the lengths down.
//
// Written from Kevin Horton's measurements ("Supervision Reverse Engineering Notes", V4.00, 2011).
class SvisionSound {
public:
  static constexpr int kClockHz = 4'000'000;
  static constexpr int kChannels = 2;
  static constexpr int kLevelPerUnit = 512; // of the converter's sixteen steps, in the synthesiser's units

  void reset();
  // The setting, 0 to 100: no part of the machine's state.
  void set_volume(int percent) { volume_ = percent; }

  void write_channel(int channel, int reg, std::uint8_t value); // 2010h-2017h: four registers for each
  void write_sample(int reg, std::uint8_t value);               // 2018h-201Ch
  void write_noise(int reg, std::uint8_t value);                // 2028h-202Ah

  struct Tick {
    bool fetched = false;  // the chip took the bus for this clock to read a byte of the sample
    bool finished = false; // the sample ended
  };
  // One clock. `read(address, bank)` gives a byte of the sample; `bank` is the 16K bank of the cartridge that
  // stands at 8000h for the chip, whatever the processor has there.
  template <typename Read>
  Tick tick(StereoSynth& out, int time, Read&& read) {
    Tick result;
    step_waves();
    if (sample_.on && --sample_.timer <= 0) {
      sample_.timer = sample_.divisor;
      if (sample_.nibbles == 0) {
        sample_.on = false;
        sample_.level = 0;
        result.finished = true;
      } else {
        if ((sample_.nibbles & 1) == 0) {
          sample_.byte = read(sample_.address, sample_.bank);
          sample_.address = static_cast<std::uint16_t>(sample_.address + 1);
          sample_.level = sample_.byte >> 4;
          result.fetched = true;
        } else {
          sample_.level = sample_.byte & 0x0F;
        }
        --sample_.nibbles;
      }
    }
    put_levels(out, time);
    return result;
  }
  void length_tick();

  // What the converters put out, 0 to 15 (for tests).
  [[nodiscard]] int left() const;
  [[nodiscard]] int right() const;
  [[nodiscard]] std::uint16_t noise_register() const { return noise_.shift; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Channel {
    int frequency = 0; // eleven bits
    int position = 0;  // clocks into the wave
    bool always_on = false;
    int duty = 0;
    int volume = 0;
    int length = 0;
  };
  struct Noise {
    int volume = 0;
    int divisor = 8;
    int timer = 8;
    int length = 0;
    bool enabled = false;
    bool left = false;
    bool right = false;
    bool always_on = false;
    bool wide = false; // fifteen bits, else seven
    std::uint16_t shift = 0x7FFF;
  };
  struct Sample {
    std::uint16_t address = 0;
    int length = 0; // in sixteens of bytes; 0 stands for 256
    int divisor = 256;
    int timer = 256;
    int nibbles = 0; // still to play
    int bank = 0;
    bool left = false;
    bool right = false;
    bool on = false;
    std::uint8_t byte = 0;
    int level = 0;
  };

  void step_waves();
  void put_levels(StereoSynth& out, int time);
  [[nodiscard]] static int channel_level(const Channel& channel);
  [[nodiscard]] int noise_level() const;

  std::array<Channel, kChannels> channels_{};
  Noise noise_{};
  Sample sample_{};
  int volume_ = 100;
  int left_level_ = 0; // as last given to the synthesiser
  int right_level_ = 0;
};

} // namespace vitrine::devices

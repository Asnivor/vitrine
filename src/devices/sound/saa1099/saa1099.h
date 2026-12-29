// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) 1998-2004 Dave Hooper; (c) 2004-2025 Dave Hooper and Simon Owen (SAASound)
// Derived from: SAASound @ 3d92322030 src/SAAFreq.cpp, SAANoise.cpp, SAAEnv.cpp, SAAAmp.cpp, SAADevice.cpp
//               (github.com/stripwax/SAASound, BSD-3-Clause: licenses/SAASound-BSD-3-Clause.txt)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// The Philips SAA 1099: six square-wave tone generators (8-bit offset, 3-bit octave), two noise
// generators (an 18-bit LFSR at a fixed rate or clocked by tone 0 or 3), two envelope generators (on
// channels 2 and 5, clocked by tone 1 or 4 or by an address write) and a 4-bit level per channel and
// side. The SAM Coupé's sound chip.
//
// The model is SAASound's, which follows the real chip (Philips' notes, the DOSBox team's reverse
// engineering, and recordings of real chips): buffered octave/offset data taken at a half-cycle's end;
// tone+noise mixed as tone*(2-noise); an enveloped channel sounds while its tone is low; and the
// envelope's level combined with the channel's through the measured pulse-density table, not a
// product.
//
// Unlike SAASound, which ticks at the output rate with oversampling, it runs event to event in the
// chip's own clock: a tone's half-period is exactly (511 - offset) << (8 - octave) clocks of 8 MHz,
// a noise period 256 << rate, so every edge falls on a whole clock. Each change in the stereo output
// goes to the machine's StereoSynth as a band-limited step at its exact moment, as the AY's do.
//
// Bus decoding is the machine's. Time is in the host's clock: call update(t) before each write, so
// the output up to then is made with the old settings.
class Saa1099 {
public:
  // `chip_clock_hz`: the SAA's clock (8 MHz on the SAM). `host_clock_hz`: the clock `frame_length`,
  // and every time passed in, is counted in.
  void init(int chip_clock_hz, int host_clock_hz, int frame_length);

  // The length of the frame that is about to end, on a machine whose frames aren't all as long.
  void set_frame_length(int frame_length) { frame_length_ = frame_length; }

  void set_volume(int volume);  // 0-100
  [[nodiscard]] int volume() const { return volume_; }
  // One channel's level in the mix, as a percentage (100 as the chip; 0 mutes it). What is heard
  // only: the chip's state is untouched.
  void set_channel_gain(int channel, int percent);
  [[nodiscard]] int channel_gain(int channel) const { return channel_gain_[static_cast<std::size_t>(channel % 6)]; }

  void reset();

  // ---- the bus ----
  // A0 high: the address register. Selecting register 24 or 25 clocks that envelope when it is set to
  // be clocked externally.
  void write_address(int value);
  void write_data(int value);
  [[nodiscard]] int selected_register() const { return address_; }
  // The last value written to each of the 32 registers (the chip has no read-back; for tools).
  [[nodiscard]] const std::array<std::uint8_t, 32>& registers() const { return registers_; }

  // ---- time ----
  // Generates output up to `host_time` into the current frame.
  void update(StereoSynth& out, int host_time);
  // Runs to the end of the frame; the next frame starts at time 0.
  void end_frame(StereoSynth& out);

  void sync_state(emu::StateArchive& ar);

  // The current output, before the volume and channel gains: per channel 0-480 a side (SAASound's
  // units). For tests.
  struct Levels {
    std::array<int, 6> left{}, right{};
  };
  [[nodiscard]] Levels levels() const;

private:
  struct Tone {
    int level = 1;
    std::int64_t remaining = 0;  // chip clocks to the next half-cycle's end
    int octave = 0, offset = 0;
    int next_octave = 0, next_offset = 0;
    bool new_data = false, ignore_offset = false;
  };
  struct Noise {
    std::uint32_t lfsr = 0xFFFFFFFF;
    int source = 0;              // 0-2: 31.25, 15.625, 7.8125 kHz at 8 MHz; 3: the tone generator
    std::int64_t remaining = 0;
  };
  struct Envelope {
    bool enabled = false, external = false, invert_right = false, looping = false;
    bool ended = true, new_data = false;
    int shape = 0, phases = 1, phase = 0, position = 0;
    int resolution = 1;  // 1: 4-bit, 2: 3-bit
    int next_data = 0;
    int left = 0, right = 0;
  };
  struct Channel {
    int left = 0, right = 0;  // the level register's halves
    bool tone = false, noise = false;
  };

  [[nodiscard]] std::int64_t tone_period(const Tone& t) const;
  void tone_set_offset(Tone& t, int offset);
  void tone_set_octave(Tone& t, int octave);
  void tone_take_new_data(Tone& t);
  void set_sync(bool sync);
  void noise_step(Noise& n);
  void envelope_control(Envelope& e, int data);
  void envelope_tick(Envelope& e);
  void envelope_load(Envelope& e, int data);
  void envelope_levels(Envelope& e);
  void run_to(StereoSynth& out, std::int64_t clock);
  void emit(StereoSynth& out);
  [[nodiscard]] std::int64_t clock_for(int host_time) const;

  // configuration (not saved: set by the machine)
  int chip_clock_ = 8'000'000, host_clock_ = 8'000'000;
  int frame_length_ = 1;
  int volume_ = 75;
  std::array<int, 6> channel_gain_{100, 100, 100, 100, 100, 100};

  // chip state
  std::array<std::uint8_t, 32> registers_{};
  int address_ = 0;
  bool sync_ = false, enabled_ = false;
  std::array<Tone, 6> tones_{};
  std::array<Noise, 2> noises_{};
  std::array<Envelope, 2> envelopes_{};
  std::array<Channel, 6> channels_{};

  // time: chip clocks run this frame, and the fraction carried into the next (in host clocks x chip)
  std::int64_t clock_ = 0;
  std::int64_t carry_ = 0;
  int last_l_ = 0, last_r_ = 0;  // what the synth has been given
};

} // namespace vitrine::devices

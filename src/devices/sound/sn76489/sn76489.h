// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: b2 by Tom Seddon (github.com/tom-seddon/b2) @ 2cd8e53a8a, src/beeb/src/SN76489.cpp, GPL-3.0

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// The Texas Instruments SN76489 family: three square-wave tones (10-bit period) and a noise channel,
// each with a 4-bit attenuation in 2 dB steps. The variants differ in the noise generator (the shift
// register's length and taps) and in what a period of 0 means. This is the BBC Micro's SN76489AN (b2's
// model, measured on the machine): a 15-bit LFSR, white noise tapping bits 0 and 1, the seed reset by
// every write to the noise register; a period of 0 counts as 1024.
//
// The chip divides its input clock by 16 (4 MHz on the BBC: 250 kHz). The machine calls tick() at that
// rate with the write-enable line and the data bus: the chip takes the byte on every tick the line is
// held low, as the real chip latches what is on the bus throughout its write cycle. Each change in the
// summed output goes to the StereoSynth as a band-limited step at its moment (`time`, in the synth's
// clock), the AY's standard.
//
// Power-on: every channel at full volume on its longest period: the BBC's beep, until the MOS writes
// its silence.
class Sn76489 {
public:
  Sn76489() { reset(true); }

  // `tone`: whether the tones keep their power-on volume (a power-on), or are silenced.
  void reset(bool tone);

  void tick(bool write, std::uint8_t value, StereoSynth& out, std::uint32_t time);
  // A byte written at once, between ticks (a VGM log's write; the BBC drives the bus through tick()).
  void write_byte(std::uint8_t value) { write(value); }

  // The family member, as a VGM header gives it: the noise register's taps (`feedback`, the bits that
  // are XORed: &0003 the BBC's SN76489AN, &0009 Sega's) and length (`width`: 15 or 16), and whether a
  // period of 0 counts as 1024 (else as 1). The BBC's is the default. Fixed per instance, not state.
  void set_variant(int feedback, int width, bool zero_is_1024);

  void set_volume(int volume);  // 0-100
  [[nodiscard]] int volume() const { return volume_; }
  // One channel's level in the mix (0-3: tones 1-3 and noise), in percent; what is heard only.
  void set_channel_gain(int channel, int percent);
  [[nodiscard]] int channel_gain(int channel) const { return gain_[static_cast<std::size_t>(channel & 3)]; }

  // The Game Gear's register for its headphones: a bit for each channel on the right (0 to 3) and the left (4 to 7).
  void set_panning(std::uint8_t channels) { panning_ = channels; }

  // The registers (for tools and the VGM log): periods and volumes (15 = loudest).
  [[nodiscard]] int period(int channel) const { return ch_[static_cast<std::size_t>(channel & 3)].freq; }
  [[nodiscard]] int attenuation(int channel) const { return ch_[static_cast<std::size_t>(channel & 3)].vol ^ 0x0F; }
  // The bytes that set every latch as it stands: each tone's period (latch and data bytes) and
  // attenuation, then the noise's (a VGM log's start, or a rip's).
  [[nodiscard]] std::array<std::uint8_t, 11> restore_bytes() const;
  // Each channel's current output, 0-15.
  [[nodiscard]] std::array<int, 4> outputs() const;

  void sync_state(emu::StateArchive& ar);

private:
  struct Channel {
    std::uint16_t freq = 1023;
    std::uint8_t vol = 15;  // 15: loudest (the register's attenuation inverted)
    std::uint16_t counter = 0;
    std::uint8_t mask = 0xFF;
  };

  void write(std::uint8_t value);
  std::uint8_t next_white();
  std::uint8_t next_periodic();
  void refresh_levels();
  [[nodiscard]] int mix(unsigned channels) const;

  [[nodiscard]] std::uint16_t period_of(std::uint16_t freq) const { return freq == 0 ? (zero_is_1024_ ? 1024 : 1) : freq; }

  std::array<Channel, 4> ch_{};
  std::uint8_t reg_ = 0;
  std::uint16_t noise_seed_ = 1 << 14;
  std::uint8_t noise_toggle_ = 1;
  std::uint8_t panning_ = 0xFF;
  std::array<int, 2> last_out_{}; // left, right
  // the variant (not state: fixed per instance)
  std::uint16_t feedback_ = 0x0003;
  int width_ = 15;
  bool zero_is_1024_ = true;
  // the mix (not state: from the settings)
  int volume_ = 75;
  std::array<int, 4> gain_{100, 100, 100, 100};
  std::array<int, 16> level_{};  // a channel's amplitude at each volume
};

} // namespace vitrine::devices

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// Konami's SCC (the 051649 "Sound Creative Chip", in Konami's MSX game cartridges): five channels, each a
// 32-sample wavetable of signed bytes played at clock / (32 x (period + 1)) with a 12-bit period and a 4-bit
// volume. In plain SCC mode channels 4 and 5 share one wavetable; SCC+ gives them separate wavetables.
// Vitrine's own, from the register map as the MSX community
// documented it (the MSX Assembly Page's and Sean Young's SCC notes).
//
// The register window is 256 bytes, which the cartridge mirrors over &9800-&9FFF (the machine passes the low
// byte): &00-&7F the four wavetables (read and written), &80-&89 the periods (low byte, then the high nibble),
// &8A-&8E the volumes, &8F the channel enables, &90-&9F a mirror of &80-&8F (write only), &E0-&FF the
// "deformation" test register. The period, volume and enable registers read &FF.
//
// Time is the host's clock (the MSX's CPU cycles), which is also the chip's (the cartridge slot's 3.58 MHz).
// The chip is lazy: every write carries its time and the output is brought up to it first. Each change in the
// summed output is a band-limited step into the machine's StereoSynth.
class Scc {
public:
  static constexpr int kChannels = 5;

  void reset();

  // Volume, 0-100 (what is heard only).
  void set_volume(int volume) { volume_ = volume; }
  // The chip: the 051649 (Konami's SCC cartridges) or the 052539 (the SCC+, in Konami's Sound Cartridge), whose
  // test ("deformation") register is at &C0-&DF rather than &E0-&FF (MAME's konami.cpp maps). Configuration, not state.
  void set_k052539(bool chip) { k052539_ = chip; }
  // The 052539's mode: plain SCC or SCC+ (separate wavetables for channels 4 and 5, the registers moved up by &20).
  void set_scc_plus(bool enabled) { scc_plus_ = enabled; }
  [[nodiscard]] bool scc_plus() const { return scc_plus_; }

  [[nodiscard]] std::uint8_t read(std::uint8_t reg) const;
  // `time`: host clocks into the frame.
  void write(std::uint8_t reg, std::uint8_t value, StereoSynth& out, std::uint32_t time);

  // Brings the output up to `time` host clocks into the frame.
  void update(StereoSynth& out, std::uint32_t time);
  // The frame of `length` host clocks ends: the next starts at 0.
  void end_frame(StereoSynth& out, std::uint32_t length);

  // ---- for debuggers and tests ----
  [[nodiscard]] int period(int ch) const { return period_[static_cast<std::size_t>(ch)]; }
  [[nodiscard]] int volume(int ch) const { return vol_[static_cast<std::size_t>(ch)]; }
  [[nodiscard]] int position(int ch) const { return pos_[static_cast<std::size_t>(ch)]; }
  [[nodiscard]] std::uint8_t enables() const { return enable_; }
  [[nodiscard]] int level() const { return level_; }

  void sync_state(emu::StateArchive& ar);

private:
  [[nodiscard]] int sample(int ch) const;
  [[nodiscard]] int mix() const;
  void emit(StereoSynth& out, std::uint32_t at);

  std::array<std::uint8_t, 160> wave_{};
  std::array<int, kChannels> period_{};
  std::array<int, kChannels> vol_{};
  std::array<int, kChannels> count_{}; // host clocks until the channel's next step
  std::array<int, kChannels> pos_{};   // its place in its wavetable (0-31)
  std::uint8_t enable_ = 0;
  std::uint8_t deform_ = 0;
  bool scc_plus_ = false;
  bool k052539_ = false;
  std::uint32_t now_ = 0; // the output is generated up to here (host clocks into the frame)
  int level_ = 0;         // the level last given to the synth
  int volume_ = 75;
};

} // namespace vitrine::devices

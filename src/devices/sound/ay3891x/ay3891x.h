// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk (not upstream) src/BizHawk.Emulation.Cores/Sound/AY391x.cs
//               (itself based on Unreal Speccy's sndchip by SMT, public domain)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>

namespace vitrine::devices {

// The AY-3-891x / YM2149 programmable sound generator: three square-wave tone channels, a noise
// generator and an envelope, with the mixer and volume DAC. The chip is stepped at its base-tick
// rate (clock / 8) and every change in the panned left/right output goes to the machine's
// StereoSynth as a band-limited step, so nothing aliases.
//
// Bus decoding (which port selects a register, which writes it) belongs to the machine; this is the
// chip. Time is in the host's clock (e.g. CPU T-states into the frame): call update(t) before each
// register write so the output up to that moment is generated with the old settings.
class Ay3891x {
public:
  enum class Variant { AY_3_8910, AY_3_8912, AY_3_8913, YM2149, AY_3_8914 };
  // Wide: B in the middle, A on the left and C on the right as loud, those two heard at half on the other side.
  // Left, Right: a chip on one side only. Stereo: A hard left, B hard right, C in the middle at half (the Gamate's
  // wiring of a headphone socket).
  enum class Pan { Mono = 0, ABC, ACB, BAC, BCA, CAB, CBA, Wide, Left, Right, Stereo };

  // `chip_clock_hz`: the AY's master clock. `host_clock_hz`: the clock `frame_length` (and every
  // time passed in) is counted in.
  void init(int chip_clock_hz, int host_clock_hz, int frame_length);
  // Frames of any length (the CPC's end on VSYNC): time runs exactly at the clocks' ratio, carried
  // across frames, and each frame ends with end_frame(out, its length).
  void init_variable(int chip_clock_hz, int host_clock_hz);

  // The AY-3-8914 (the Intellivision's) has its registers in another order, which ay8914_register() turns into this
  // one's, and two bits for the envelope in a volume register: the envelope as it is, a half of it or a quarter.
  void set_variant(Variant v);
  [[nodiscard]] static constexpr int ay8914_register(int address) {
    constexpr std::array<int, 16> kOrder = {0, 2, 4, 11, 1, 3, 5, 12, 7, 6, 13, 8, 9, 10, 14, 15};
    return kOrder[static_cast<std::size_t>(address & 15)];
  }
  // The DAC heard, apart from the variant (whose register reads a program can see): the jukebox lets a listener
  // pick the AY's or the YM's levels for a file that doesn't say. Automatic: the variant's.
  enum class Dac { Automatic, Ay, Ym };
  void set_dac(Dac dac);
  [[nodiscard]] Variant variant() const { return variant_; }
  // The DAC heard: the YM's (the variant's, or the override's).
  [[nodiscard]] bool ym_dac() const { return dac_ == Dac::Automatic ? variant_ == Variant::YM2149 : dac_ == Dac::Ym; }
  // YM2149 with /SEL low: the input clock is halved. Set before init().
  void set_half_clock(bool half) { half_clock_ = half; }
  void set_pan(Pan pan);
  [[nodiscard]] Pan pan() const { return pan_; }
  void set_side_outputs(bool left, bool right);
  void set_volume(int volume);  // 0-100
  [[nodiscard]] int volume() const { return volume_; }
  // One channel's level in the mix, as a percentage (100 as the chip; 0 mutes it). What is heard only:
  // the chip's state is untouched.
  void set_channel_gain(int channel, int percent);
  [[nodiscard]] int channel_gain(int channel) const { return channel_gain_[static_cast<std::size_t>(channel % 3)]; }

  // Whether the chip's output reaches the synth at all: a machine that switches it with an analogue multiplexer (the
  // Dragon Professional). The generators run on while it is off. Call update() first; the step is heard at the next
  // base tick. Not state: the machine sets it again from its own after loading one.
  void set_output_connected(bool on) { output_connected_ = on; }

  void reset();

  // ---- the bus ----
  void select_register(int reg) { active_register_ = static_cast<std::uint8_t>(reg); }
  [[nodiscard]] int selected_register() const { return active_register_; }
  [[nodiscard]] int read() const;
  void write(int value);
  // I/O ports: read callbacks (absent on machines that don't wire them).
  std::function<std::uint8_t()> port_a_input;
  std::function<std::uint8_t()> port_b_input;
  [[nodiscard]] const std::array<int, 16>& registers() const { return registers_; }

  // ---- time ----
  // Generates output up to `host_time` into the current frame.
  void update(StereoSynth& out, int host_time);
  // Runs to the end of the frame; the next frame starts at time 0.
  void end_frame(StereoSynth& out);
  // The same for a frame of `frame_length` host cycles (init_variable).
  void end_frame(StereoSynth& out, int frame_length);

  void sync_state(emu::StateArchive& ar);

private:
  void rebuild_volume_tables();
  void set_envelope_shifts();

  // configuration (not saved: set by the machine)
  Variant variant_ = Variant::AY_3_8912;
  Dac dac_ = Dac::Automatic;
  bool half_clock_ = false;
  Pan pan_ = Pan::ABC;
  bool left_output_ = true;
  bool right_output_ = true;
  int volume_ = 75;
  std::array<int, 3> channel_gain_{100, 100, 100};
  bool output_connected_ = true;
  int frame_length_ = 1;
  int base_ticks_per_frame_ = 1;
  std::array<std::array<std::uint32_t, 32>, 6> volume_tables_{};

  // chip state
  std::array<int, 16> registers_{};
  std::array<int, 16> raw_write_{};
  std::uint8_t active_register_ = 0;
  int bit_a_ = 0, bit_b_ = 0, bit_c_ = 0, bit_n_ = 0;
  int e_state_ = 0, e_direction_ = 0;
  int noise_seed_ = 0xFFFF;
  int bit0_ = 0, bit1_ = 0, bit2_ = 0, bit3_ = 0, bit4_ = 0, bit5_ = 0;
  int e_mask_a_ = 0, e_mask_b_ = 0, e_mask_c_ = 0;
  int e_shift_a_ = 0, e_shift_b_ = 0, e_shift_c_ = 0;  // from the volume registers (AY-3-8914)
  int v_a_ = 1, v_b_ = 1, v_c_ = 1;
  int count_a_ = 0, count_b_ = 0, count_c_ = 0, count_e_ = 0, count_n_ = 0;
  int divider_a_ = 0, divider_b_ = 0, divider_c_ = 0, divider_e_ = 0, divider_n_ = 0;
  bool port_a_is_input_ = true, port_b_is_input_ = true;
  int last_l_ = 0, last_r_ = 0;
  int tick_ = 0;  // base ticks generated so far this frame
  // variable frames: base ticks = (host time x num + phase) / den
  bool variable_ = false;
  std::int64_t rate_num_ = 1, rate_den_ = 1, phase_ = 0;
};

} // namespace vitrine::devices

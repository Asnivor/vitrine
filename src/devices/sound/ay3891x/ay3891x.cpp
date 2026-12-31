// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Copyright (c) Peter Sovietov (the YM2149's measured DAC levels)
// Derived from: BizHawk (not upstream) src/BizHawk.Emulation.Cores/Sound/AY391x.cs
//               (itself based on Unreal Speccy's sndchip by SMT, public domain);
//               the YM2149's DAC table from ayumi (github.com/true-grue/ayumi, ayumi.c, MIT)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/sound/ay3891x/ay3891x.h"

#include <algorithm>
#include <cmath>

namespace vitrine::devices {

namespace {

constexpr int kNoiseSeed = 0xFFFF;
constexpr int AY_A_FINE = 0;
constexpr int AY_A_COARSE = 1;
constexpr int AY_B_FINE = 2;
constexpr int AY_B_COARSE = 3;
constexpr int AY_C_FINE = 4;
constexpr int AY_C_COARSE = 5;
constexpr int AY_E_FINE = 11;
constexpr int AY_E_COARSE = 12;
constexpr int AY_E_SHAPE = 13;

// Left/right share (percent) of channels A, B, C for each panning layout.
constexpr std::array<std::array<std::uint32_t, 6>, 11> kPanTabs{{
    {50, 50, 50, 50, 50, 50},     // mono
    {100, 10, 66, 66, 10, 100},   // ABC
    {100, 10, 10, 100, 66, 66},   // ACB
    {66, 66, 100, 10, 10, 100},   // BAC
    {10, 100, 100, 10, 66, 66},   // BCA
    {66, 66, 10, 100, 100, 10},   // CAB
    {10, 100, 66, 66, 100, 10},   // CBA
    {100, 50, 100, 100, 50, 100}, // Wide
    {75, 0, 75, 0, 75, 0},        // Left
    {0, 75, 0, 75, 0, 75},        // Right
    {100, 0, 0, 100, 50, 50},     // Stereo: A left, B right, C half in both
}};

// The AY's 16-level DAC (each level doubled to index the envelope's 32 steps): Lion17's measurement, as Unreal
// Speccy and ZXTune have it.
constexpr std::array<std::uint32_t, 32> kAyVolumes{
    0x0000, 0x0000, 0x0340, 0x0340, 0x04C0, 0x04C0, 0x06F2, 0x06F2, 0x0A44, 0x0A44, 0x0F13,
    0x0F13, 0x1510, 0x1510, 0x227E, 0x227E, 0x289F, 0x289F, 0x414E, 0x414E, 0x5B21, 0x5B21,
    0x7258, 0x7258, 0x905E, 0x905E, 0xB550, 0xB550, 0xD7A0, 0xD7A0, 0xFFFF, 0xFFFF,
};

// The YM2149's 32-level DAC, as measured (ayumi's table, scaled to 16 bits; ZXTune's agrees within 3% above the
// quietest levels). Its two lowest steps are silent and the quiet ones near it, unlike an even 1.5 dB a step.
constexpr std::array<std::uint32_t, 32> kYmVolumes{
    0x0000, 0x0000, 0x0131, 0x01FA, 0x02CE, 0x0393, 0x045A, 0x0520, 0x063D, 0x079A, 0x08FA,
    0x0A57, 0x0C6D, 0x0EEF, 0x116C, 0x13E9, 0x17AF, 0x1C70, 0x2137, 0x2603, 0x2D3A, 0x3628,
    0x3F13, 0x47F6, 0x556F, 0x6682, 0x77A6, 0x88D0, 0xA29A, 0xC20C, 0xE142, 0xFFFF,
};

} // namespace

void Ay3891x::init(int chip_clock_hz, int host_clock_hz, int frame_length) {
  frame_length_ = frame_length;
  // The tone and noise generators run at the base-tick rate, clock / 8 (/16 with the YM's /SEL low).
  const double base_tick_rate = chip_clock_hz / (half_clock_ ? 16.0 : 8.0);
  base_ticks_per_frame_ = static_cast<int>(std::nearbyint(base_tick_rate * frame_length / static_cast<double>(host_clock_hz)));
  rebuild_volume_tables();
  reset();
}

void Ay3891x::init_variable(int chip_clock_hz, int host_clock_hz) {
  variable_ = true;
  // base ticks run at clock / 8 (/16 with the YM's /SEL low)
  std::int64_t num = chip_clock_hz, den = static_cast<std::int64_t>(host_clock_hz) * (half_clock_ ? 16 : 8);
  std::int64_t a = num, b = den;
  while (b != 0) {
    const auto r = a % b;
    a = b;
    b = r;
  }
  rate_num_ = num / a;
  rate_den_ = den / a;
  phase_ = 0;
  frame_length_ = 1 << 30;  // no clamp: a frame is as long as the machine says
  rebuild_volume_tables();
  reset();
}

void Ay3891x::set_variant(Variant v) {
  variant_ = v;
  rebuild_volume_tables();
}

void Ay3891x::set_dac(Dac dac) {
  dac_ = dac;
  rebuild_volume_tables();
}

void Ay3891x::set_pan(Pan pan) {
  pan_ = pan;
  rebuild_volume_tables();
}

void Ay3891x::set_side_outputs(bool left, bool right) {
  left_output_ = left;
  right_output_ = right;
  rebuild_volume_tables();
}

void Ay3891x::set_volume(int volume) {
  volume_ = volume;
  rebuild_volume_tables();
}

void Ay3891x::set_channel_gain(int channel, int percent) {
  channel_gain_[static_cast<std::size_t>(channel % 3)] = std::clamp(percent, 0, 400);
  rebuild_volume_tables();
}

void Ay3891x::rebuild_volume_tables() {
  constexpr int upper_floor = 40000;
  constexpr int inc = (0xFFFF - upper_floor) / 100;
  const std::uint64_t vol = static_cast<std::uint64_t>(inc) * static_cast<std::uint64_t>(volume_);
  const auto& amps = ym_dac() ? kYmVolumes : kAyVolumes;
  const auto& pan = kPanTabs[static_cast<std::size_t>(pan_)];
  for (std::size_t j = 0; j < 6; ++j) {
    for (std::size_t i = 0; i < 32; ++i) {
      const auto gain = static_cast<std::uint64_t>(channel_gain_[j / 2]);
      const bool side = (j & 1) == 0 ? left_output_ : right_output_;
      volume_tables_[j][i] =
          static_cast<std::uint32_t>((pan[j] * amps[i] * vol * gain * (side ? 1ull : 0ull)) /
                                     (3ull * 65535 * 100 * 100));
    }
  }
}

void Ay3891x::reset() {
  registers_.fill(0);
  raw_write_.fill(0);
  active_register_ = 0;
  // The 17-bit noise LFSR, kept complemented (Unreal Speccy's form, shifting in 1 XOR the taps):
  // all ones is the state that never leaves itself, so it starts as Unreal Speccy starts it. (BizHawk
  // started it at &1FFFF, all ones, so the noise never sounded.)
  noise_seed_ = kNoiseSeed;
  bit_a_ = bit_b_ = bit_c_ = bit_n_ = 0;
  e_state_ = 0;
  e_direction_ = 0;
  count_a_ = count_b_ = count_c_ = count_e_ = count_n_ = 0;
  divider_a_ = divider_b_ = divider_c_ = divider_e_ = 0;
  divider_n_ = 2;  // register 6 = 0, which runs as 1 (a write of 0 to it now changes nothing, so it can't set this)
  bit0_ = bit1_ = bit2_ = bit3_ = bit4_ = bit5_ = 0;  // reg 7 = 0: every channel enabled (active low)
  e_mask_a_ = e_mask_b_ = e_mask_c_ = 0;
  e_shift_a_ = e_shift_b_ = e_shift_c_ = 0;
  v_a_ = v_b_ = v_c_ = 1;  // volume 0 -> amplitude index 1 -> silent
  port_a_is_input_ = port_b_is_input_ = true;
  // last_l_/last_r_ are left alone: they track what the synth has been given.
}

int Ay3891x::read() const {
  const bool has_port_a = variant_ != Variant::AY_3_8913;
  const bool has_port_b = variant_ == Variant::AY_3_8910 || variant_ == Variant::YM2149 || variant_ == Variant::AY_3_8914;
  if (active_register_ == 14 && has_port_a && port_a_input) {
    return port_a_is_input_ ? port_a_input() : (port_a_input() & registers_[14]);
  }
  if (active_register_ == 15 && has_port_b && port_b_input) {
    return port_b_is_input_ ? port_b_input() : (port_b_input() & registers_[15]);
  }
  if (active_register_ >= 16) {
    return 0xFF;
  }
  // The YM returns what was written; the AY reads undefined bits back as 0.
  return variant_ == Variant::YM2149 ? raw_write_[active_register_] : registers_[active_register_];
}

void Ay3891x::write(int value) {
  if (active_register_ >= 0x10) {
    return;
  }
  raw_write_[active_register_] = value & 0xFF;

  int val = value & 0xFF;
  switch (active_register_) {
  case 1: case 3: case 5: case 13: val &= 0x0F; break;
  case 6: val &= 0x1F; break;
  case 8: case 9: case 10: val &= variant_ == Variant::AY_3_8914 ? 0x3F : 0x1F; break;
  default: break;
  }
  if (active_register_ != 13 && registers_[active_register_] == val) {
    return;
  }
  registers_[active_register_] = val;

  switch (active_register_) {
  case 0:
  case 1: divider_a_ = registers_[AY_A_FINE] | (registers_[AY_A_COARSE] << 8); break;
  case 2:
  case 3: divider_b_ = registers_[AY_B_FINE] | (registers_[AY_B_COARSE] << 8); break;
  case 4:
  case 5: divider_c_ = registers_[AY_C_FINE] | (registers_[AY_C_COARSE] << 8); break;
  case 6: divider_n_ = std::max(val, 1) * 2; break;  // (a period of 0 runs as 1, as on the chip: ayumi's)
  case 7:
    bit0_ = 0 - ((val >> 0) & 1);
    bit1_ = 0 - ((val >> 1) & 1);
    bit2_ = 0 - ((val >> 2) & 1);
    bit3_ = 0 - ((val >> 3) & 1);
    bit4_ = 0 - ((val >> 4) & 1);
    bit5_ = 0 - ((val >> 5) & 1);
    port_a_is_input_ = (val & 0x40) == 0;
    port_b_is_input_ = (val & 0x80) == 0;
    break;
  case 8:
    e_mask_a_ = (val & 0x30) != 0 ? -1 : 0;
    set_envelope_shifts();
    v_a_ = ((val & 0x0F) * 2 + 1) & ~e_mask_a_;
    break;
  case 9:
    e_mask_b_ = (val & 0x30) != 0 ? -1 : 0;
    set_envelope_shifts();
    v_b_ = ((val & 0x0F) * 2 + 1) & ~e_mask_b_;
    break;
  case 10:
    e_mask_c_ = (val & 0x30) != 0 ? -1 : 0;
    set_envelope_shifts();
    v_c_ = ((val & 0x0F) * 2 + 1) & ~e_mask_c_;
    break;
  case 11:
  case 12: divider_e_ = registers_[AY_E_FINE] | (registers_[AY_E_COARSE] << 8); break;
  case 13:
    count_e_ = 0;
    if ((registers_[AY_E_SHAPE] & 4) != 0) {
      e_state_ = 0;  // attack
      e_direction_ = 1;
    } else {
      e_state_ = 31;  // decay
      e_direction_ = -1;
    }
    break;
  default: break;
  }
}

void Ay3891x::set_envelope_shifts() {
  if (variant_ != Variant::AY_3_8914) {
    return;
  }
  const auto shift = [this](std::size_t reg) {
    const int part = (registers_[reg] >> 4) & 3;
    return part == 0 ? 0 : 3 - part;
  };
  e_shift_a_ = shift(8);
  e_shift_b_ = shift(9);
  e_shift_c_ = shift(10);
}

void Ay3891x::update(StereoSynth& out, int host_time) {
  if (host_time > frame_length_) {
    host_time = frame_length_;
  }
  const int target = variable_ ? static_cast<int>((static_cast<std::int64_t>(host_time) * rate_num_ + phase_) / rate_den_)
                               : static_cast<int>(static_cast<std::int64_t>(base_ticks_per_frame_) * host_time / frame_length_);
  while (tick_ < target) {
    if (++count_a_ >= divider_a_) { count_a_ = 0; bit_a_ ^= -1; }
    if (++count_b_ >= divider_b_) { count_b_ = 0; bit_b_ ^= -1; }
    if (++count_c_ >= divider_c_) { count_c_ = 0; bit_c_ ^= -1; }
    if (++count_n_ >= divider_n_) {
      count_n_ = 0;
      noise_seed_ = ((noise_seed_ * 2 + 1) ^ (((noise_seed_ >> 16) ^ (noise_seed_ >> 13)) & 1)) & 0x1FFFF;
      bit_n_ = 0 - ((noise_seed_ >> 16) & 1);
    }
    if (++count_e_ >= divider_e_) {
      count_e_ = 0;
      e_state_ += e_direction_;
      if ((e_state_ & ~31) != 0) {
        const int sh = registers_[AY_E_SHAPE];
        if (sh <= 7 || sh == 9 || sh == 15) {
          e_state_ = e_direction_ = 0;
        } else if (sh == 8 || sh == 12) {
          e_state_ &= 31;
        } else if (sh == 10 || sh == 14) {
          e_direction_ = -e_direction_;
          e_state_ += e_direction_;
        } else {
          e_state_ = 31;
          e_direction_ = 0;
        }
      }
    }

    const auto mix_a = static_cast<std::size_t>(((e_mask_a_ & (e_state_ >> e_shift_a_)) | v_a_) & ((bit_a_ | bit0_) & (bit_n_ | bit3_)));
    const auto mix_b = static_cast<std::size_t>(((e_mask_b_ & (e_state_ >> e_shift_b_)) | v_b_) & ((bit_b_ | bit1_) & (bit_n_ | bit4_)));
    const auto mix_c = static_cast<std::size_t>(((e_mask_c_ & (e_state_ >> e_shift_c_)) | v_c_) & ((bit_c_ | bit2_) & (bit_n_ | bit5_)));
    int l = static_cast<int>(volume_tables_[0][mix_a] + volume_tables_[2][mix_b] + volume_tables_[4][mix_c]);
    int r = static_cast<int>(volume_tables_[1][mix_a] + volume_tables_[3][mix_b] + volume_tables_[5][mix_c]);
    if (!output_connected_) {
      l = r = 0;
    }
    if (l != last_l_ || r != last_r_) {
      // The tick's moment in host time.
      const auto t = variable_ ? static_cast<std::uint32_t>(
                                     std::max<std::int64_t>(0, (tick_ * rate_den_ - phase_ + rate_num_ - 1) / rate_num_))
                               : static_cast<std::uint32_t>(static_cast<std::int64_t>(tick_) * frame_length_ / base_ticks_per_frame_);
      out.add_delta(t, l - last_l_, r - last_r_);
      last_l_ = l;
      last_r_ = r;
    }
    ++tick_;
  }
}

void Ay3891x::end_frame(StereoSynth& out) {
  update(out, frame_length_);
  tick_ = 0;
}

void Ay3891x::end_frame(StereoSynth& out, int frame_length) {
  update(out, frame_length);
  phase_ = (static_cast<std::int64_t>(frame_length) * rate_num_ + phase_) % rate_den_;
  tick_ = 0;
}

void Ay3891x::sync_state(emu::StateArchive& ar) {
  ar.section("AY3891x", 2, [&] {
    ar.sync_array("registers", std::span(registers_));
    ar.sync_array("raw_write", std::span(raw_write_));
    ar.sync("active_register", active_register_);
    ar.sync("bit_a", bit_a_);
    ar.sync("bit_b", bit_b_);
    ar.sync("bit_c", bit_c_);
    ar.sync("bit_n", bit_n_);
    ar.sync("e_state", e_state_);
    ar.sync("e_direction", e_direction_);
    ar.sync("noise_seed", noise_seed_);
    if (ar.is_reading() && (noise_seed_ & 0x1FFFF) == 0x1FFFF) {
      noise_seed_ = kNoiseSeed;  // a state saved stuck (before the fix above): its noise starts again
    }
    ar.sync("bit0", bit0_);
    ar.sync("bit1", bit1_);
    ar.sync("bit2", bit2_);
    ar.sync("bit3", bit3_);
    ar.sync("bit4", bit4_);
    ar.sync("bit5", bit5_);
    ar.sync("e_mask_a", e_mask_a_);
    ar.sync("e_mask_b", e_mask_b_);
    ar.sync("e_mask_c", e_mask_c_);
    ar.sync("v_a", v_a_);
    ar.sync("v_b", v_b_);
    ar.sync("v_c", v_c_);
    ar.sync("count_a", count_a_);
    ar.sync("count_b", count_b_);
    ar.sync("count_c", count_c_);
    ar.sync("count_e", count_e_);
    ar.sync("count_n", count_n_);
    ar.sync("divider_a", divider_a_);
    ar.sync("divider_b", divider_b_);
    ar.sync("divider_c", divider_c_);
    ar.sync("divider_e", divider_e_);
    ar.sync("divider_n", divider_n_);
    if (ar.is_reading() && divider_n_ == 0) {
      divider_n_ = 2;  // a state saved before period 0 ran as 1
    }
    ar.sync("port_a_is_input", port_a_is_input_);
    ar.sync("port_b_is_input", port_b_is_input_);
    ar.sync("last_l", last_l_);
    ar.sync("last_r", last_r_);
    ar.sync("tick", tick_);
    if (ar.is_reading()) {
      set_envelope_shifts();
    }
    if (ar.section_version() >= 2) {
      ar.sync("phase", phase_);  // variable frames' carried fraction of a tick
    }
  });
}

} // namespace vitrine::devices

// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) 1998-2004 Dave Hooper; (c) 2004-2025 Dave Hooper and Simon Owen (SAASound)
// Derived from: SAASound @ 3d92322030 src/SAAFreq.cpp, SAANoise.cpp, SAAEnv.cpp, SAAAmp.cpp, SAADevice.cpp
//               (github.com/stripwax/SAASound, BSD-3-Clause: licenses/SAASound-BSD-3-Clause.txt)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/sound/saa1099/saa1099.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

// The envelope shapes (register 24/25 bits 1-3): phases, whether it loops, and the level at each
// position, for 4-bit and 3-bit resolution. SAASound's cs_EnvData.
struct Shape {
  int phases;
  bool looping;
  std::uint8_t levels[2][2][16];  // [resolution: 4-bit, 3-bit][phase][position]
};
constexpr Shape kShapes[8] = {
    {1, false, {{{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
                {{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}}}},
    {1, true, {{{15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15}, {15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15}},
               {{14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14}, {14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14}}}},
    {1, false, {{{15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0}, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
                {{14, 14, 12, 12, 10, 10, 8, 8, 6, 6, 4, 4, 2, 2, 0, 0}, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}}}},
    {1, true, {{{15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0}, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
               {{14, 14, 12, 12, 10, 10, 8, 8, 6, 6, 4, 4, 2, 2, 0, 0}, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}}}},
    {2, false, {{{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}, {15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0}},
                {{0, 0, 2, 2, 4, 4, 6, 6, 8, 8, 10, 10, 12, 12, 14, 14}, {14, 14, 12, 12, 10, 10, 8, 8, 6, 6, 4, 4, 2, 2, 0, 0}}}},
    {2, true, {{{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}, {15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0}},
               {{0, 0, 2, 2, 4, 4, 6, 6, 8, 8, 10, 10, 12, 12, 14, 14}, {14, 14, 12, 12, 10, 10, 8, 8, 6, 6, 4, 4, 2, 2, 0, 0}}}},
    {1, false, {{{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
                {{0, 0, 2, 2, 4, 4, 6, 6, 8, 8, 10, 10, 12, 12, 14, 14}, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}}}},
    {1, true, {{{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
               {{0, 0, 2, 2, 4, 4, 6, 6, 8, 8, 10, 10, 12, 12, 14, 14}, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}}}},
};

// An enveloped channel's level: the low-pass of the AND of the level's and the envelope's
// pulse-density patterns, [level / 2][envelope level]. SAASound's EffectiveAmplitude table.
constexpr std::uint8_t kPdm[8][16] = {
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8},
    {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15},
    {0, 2, 3, 5, 6, 8, 9, 11, 12, 14, 15, 17, 18, 20, 21, 23},
    {0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30},
    {0, 3, 5, 8, 10, 13, 15, 18, 20, 23, 25, 28, 30, 33, 35, 38},
    {0, 3, 6, 9, 12, 15, 18, 21, 24, 27, 30, 33, 36, 39, 42, 45},
    {0, 4, 7, 11, 14, 18, 21, 25, 28, 32, 35, 39, 42, 46, 49, 53},
};

constexpr std::int64_t kNoiseBase = 256;  // chip clocks per noise step at rate 0 (31.25 kHz at 8 MHz)
constexpr int kFullScale = 480 * 6;        // all six channels at full level, one side

} // namespace

void Saa1099::init(int chip_clock_hz, int host_clock_hz, int frame_length) {
  chip_clock_ = chip_clock_hz;
  host_clock_ = host_clock_hz;
  frame_length_ = frame_length;
  reset();
}

void Saa1099::set_volume(int volume) { volume_ = std::clamp(volume, 0, 100); }

void Saa1099::set_channel_gain(int channel, int percent) {
  channel_gain_[static_cast<std::size_t>(channel % 6)] = std::clamp(percent, 0, 400);
}

void Saa1099::reset() {
  registers_ = {};
  address_ = 0;
  sync_ = false;
  enabled_ = false;
  for (auto& t : tones_) {
    t = Tone{};
    t.remaining = tone_period(t);
  }
  for (auto& n : noises_) {
    n = Noise{};
    n.remaining = kNoiseBase;
  }
  for (auto& e : envelopes_) {
    e = Envelope{};
    envelope_levels(e);
  }
  channels_ = {};
  // clock_, carry_ and last_l_/last_r_ are left alone: they track the frame and what the synth has.
}

std::int64_t Saa1099::tone_period(const Tone& t) const {
  return static_cast<std::int64_t>(511 - t.offset) << (8 - t.octave);
}

// ---- tone generators (SAAFreq) ----

void Saa1099::tone_set_offset(Tone& t, int offset) {
  if (!sync_) {
    t.next_offset = offset;
    t.new_data = true;
    // Philips: octave then offset data, both new, and only the octave is taken at the next
    // half-cycle; the offset waits for the one after.
    if (t.next_octave == t.octave) {
      t.ignore_offset = true;
    }
  } else {
    t.new_data = false;
    t.ignore_offset = false;
    t.offset = t.next_offset = offset;
    t.octave = t.next_octave;
    t.remaining = tone_period(t);  // held at the start of a half-cycle while sync is set
  }
}

void Saa1099::tone_set_octave(Tone& t, int octave) {
  if (!sync_) {
    t.next_octave = octave;
    t.new_data = true;
    t.ignore_offset = false;
  } else {
    t.new_data = false;
    t.ignore_offset = false;
    t.octave = t.next_octave = octave;
    t.offset = t.next_offset;
    t.remaining = tone_period(t);
  }
}

void Saa1099::tone_take_new_data(Tone& t) {
  if (!t.new_data) {
    return;
  }
  t.octave = t.next_octave;
  if (!t.ignore_offset) {
    t.offset = t.next_offset;
    t.new_data = false;
  }
  t.ignore_offset = false;
}

void Saa1099::set_sync(bool sync) {
  sync_ = sync;
  if (sync) {
    for (auto& t : tones_) {
      t.level = 1;  // (the Fred 59 Space Demo's sampled sound needs this)
      t.octave = t.next_octave;
      t.offset = t.next_offset;
      t.remaining = tone_period(t);
    }
    for (auto& n : noises_) {
      n.remaining = kNoiseBase << n.source % 3;
    }
  }
}

// ---- noise (SAANoise): an 18-bit Galois LFSR, x^18 + x^11 + x^1 (Jepael's measurements) ----

void Saa1099::noise_step(Noise& n) { n.lfsr = (n.lfsr & 1) != 0 ? (n.lfsr >> 1) ^ 0x20400 : n.lfsr >> 1; }

// ---- envelopes (SAAEnv) ----

void Saa1099::envelope_control(Envelope& e, int data) {
  const bool enabled = (data & 0x80) != 0;
  if (!enabled && !e.enabled) {
    return;
  }
  e.enabled = enabled;
  if (!enabled) {
    e.ended = true;  // later changes take effect at once
    return;
  }
  // The resolution takes effect at once. From 4-bit to 3-bit the position's low bit is dropped;
  // from 3-bit to 4-bit it is set (SAASound's test case envext_34b).
  const int resolution = (data & 0x10) != 0 ? 2 : 1;
  if (e.resolution == 1 && resolution == 2) {
    e.position &= 0xE;
  } else if (e.resolution == 2 && resolution == 1) {
    e.position |= 0x1;
  }
  e.resolution = resolution;
  if (e.ended) {
    envelope_load(e, data);
    e.new_data = false;
  } else {
    envelope_levels(e);
    e.new_data = true;
    e.next_data = data;
  }
}

void Saa1099::envelope_tick(Envelope& e) {
  if (!e.enabled) {
    e.ended = true;
    e.phase = 0;
    e.position = 0;
    return;
  }
  if (e.ended) {
    return;
  }
  e.position += e.resolution;
  bool take_new_data = false;
  if (e.position >= 16) {
    ++e.phase;
    if (e.phase == e.phases) {
      if (!e.looping) {
        e.ended = true;  // point (3): the end, at level 0
        take_new_data = true;
      } else {
        // point (4): the loop. Data latched before now is taken here; data written after waits for
        // the next time round (test case envext_34c).
        e.ended = false;
        e.phase = 0;
        e.position -= 16;
        take_new_data = true;
      }
    } else {
      e.ended = false;
      e.position -= 16;
    }
  } else {
    e.ended = false;
  }
  if (e.new_data && take_new_data) {
    e.new_data = false;
    envelope_load(e, e.next_data);
  } else {
    envelope_levels(e);
  }
}

void Saa1099::envelope_levels(Envelope& e) {
  const auto& shape = kShapes[e.shape];
  const int r = e.resolution == 2 ? 1 : 0;
  // every non-looping shape sustains at 0
  e.left = e.ended && !e.looping ? 0 : shape.levels[r][e.phase][e.position];
  e.right = e.invert_right ? (r == 1 ? 14 : 15) - e.left : e.left;
}

void Saa1099::envelope_load(Envelope& e, int data) {
  e.phase = 0;
  e.position = 0;
  e.shape = (data >> 1) & 7;
  e.invert_right = (data & 0x01) != 0;
  e.external = (data & 0x20) != 0;
  e.phases = kShapes[e.shape].phases;
  e.looping = kShapes[e.shape].looping;
  e.resolution = (data & 0x10) != 0 ? 2 : 1;
  e.enabled = (data & 0x80) != 0;
  e.ended = !e.enabled;
  envelope_levels(e);
}

// ---- the bus ----

void Saa1099::write_address(int value) {
  address_ = value & 31;
  // the address write is an envelope's external clock
  if (address_ == 24 || address_ == 25) {
    auto& e = envelopes_[static_cast<std::size_t>(address_ - 24)];
    if (e.external && e.enabled) {
      envelope_tick(e);
    }
  }
}

void Saa1099::write_data(int value) {
  const auto v = static_cast<std::uint8_t>(value);
  registers_[static_cast<std::size_t>(address_)] = v;
  switch (address_) {
  case 0: case 1: case 2: case 3: case 4: case 5: {
    auto& c = channels_[static_cast<std::size_t>(address_)];
    c.left = v & 0x0F;
    c.right = v >> 4;
    break;
  }
  case 8: case 9: case 10: case 11: case 12: case 13:
    tone_set_offset(tones_[static_cast<std::size_t>(address_ - 8)], v);
    break;
  case 16: case 17: case 18: {
    const auto i = static_cast<std::size_t>((address_ - 16) * 2);
    tone_set_octave(tones_[i], v & 7);
    tone_set_octave(tones_[i + 1], (v >> 4) & 7);
    break;
  }
  case 20:
    for (std::size_t i = 0; i < 6; ++i) {
      channels_[i].tone = (v >> i & 1) != 0;
    }
    break;
  case 21:
    for (std::size_t i = 0; i < 6; ++i) {
      channels_[i].noise = (v >> i & 1) != 0;
    }
    break;
  case 22:
    for (std::size_t i = 0; i < 2; ++i) {
      auto& n = noises_[i];
      const int source = (v >> (i * 4)) & 3;
      if (source != n.source && source != 3) {
        // a new rate: the step part done carries over in proportion
        const auto old_period = kNoiseBase << (n.source % 3);
        const auto new_period = kNoiseBase << source;
        n.remaining = n.source == 3 ? new_period : std::max<std::int64_t>(1, n.remaining * new_period / old_period);
      }
      n.source = source;
    }
    break;
  case 24: case 25:
    envelope_control(envelopes_[static_cast<std::size_t>(address_ - 24)], v);
    break;
  case 28: {
    const bool sync = (v & 0x02) != 0;
    if (sync != sync_) {
      set_sync(sync);
    }
    enabled_ = (v & 0x01) != 0;
    break;
  }
  default:
    break;
  }
}

// ---- output ----

Saa1099::Levels Saa1099::levels() const {
  Levels out;
  if (sync_ || !enabled_) {
    return out;
  }
  for (std::size_t i = 0; i < 6; ++i) {
    const auto& c = channels_[i];
    const int tone = tones_[i].level;
    const int noise = static_cast<int>(noises_[i / 3].lfsr & 1);
    // 0, 1 or 2: tone and noise together sound as tone * (2 - noise)
    const int mix = c.tone ? (c.noise ? tone * (2 - noise) : tone * 2) : (c.noise ? noise * 2 : 0);
    const auto& e = envelopes_[i / 3];
    if ((i == 2 || i == 5) && e.enabled) {
      // an enveloped channel sounds while its tone is low
      out.left[i] = kPdm[c.left >> 1][e.left] * 4 * (2 - mix);
      out.right[i] = kPdm[c.right >> 1][e.right] * 4 * (2 - mix);
    } else {
      out.left[i] = c.left * mix * 16;
      out.right[i] = c.right * mix * 16;
    }
  }
  return out;
}

void Saa1099::emit(StereoSynth& out) {
  const auto lv = levels();
  std::int64_t l = 0, r = 0;
  for (std::size_t i = 0; i < 6; ++i) {
    l += static_cast<std::int64_t>(lv.left[i]) * channel_gain_[i];
    r += static_cast<std::int64_t>(lv.right[i]) * channel_gain_[i];
  }
  // full scale as the AY's at the same volume: 254 per volume step
  const auto scale = [&](std::int64_t v) { return static_cast<int>(v * 254 * volume_ / (std::int64_t{kFullScale} * 100)); };
  const int left = scale(l), right = scale(r);
  if (left != last_l_ || right != last_r_) {
    // the clock's moment in host time
    auto t = (clock_ * host_clock_ - carry_) / chip_clock_;
    t = std::clamp<std::int64_t>(t, 0, frame_length_);
    out.add_delta(static_cast<std::uint32_t>(t), left - last_l_, right - last_r_);
    last_l_ = left;
    last_r_ = right;
  }
}

std::int64_t Saa1099::clock_for(int host_time) const {
  return (static_cast<std::int64_t>(host_time) * chip_clock_ + carry_) / host_clock_;
}

void Saa1099::run_to(StereoSynth& out, std::int64_t target) {
  while (clock_ < target) {
    std::int64_t step = target - clock_;
    if (!sync_) {
      for (const auto& t : tones_) {
        step = std::min(step, t.remaining);
      }
      for (const auto& n : noises_) {
        if (n.source != 3) {
          step = std::min(step, n.remaining);
        }
      }
    }
    clock_ += step;
    if (!sync_) {
      for (auto& n : noises_) {
        if (n.source != 3 && (n.remaining -= step) == 0) {
          noise_step(n);
          n.remaining = kNoiseBase << n.source;
        }
      }
      for (std::size_t i = 0; i < 6; ++i) {
        auto& t = tones_[i];
        if ((t.remaining -= step) != 0) {
          continue;
        }
        t.level ^= 1;
        // what each tone drives: 0 and 3 the noise generators, 1 and 4 the envelopes
        if ((i == 0 || i == 3) && noises_[i / 3].source == 3) {
          noise_step(noises_[i / 3]);
        } else if (i == 1 || i == 4) {
          auto& e = envelopes_[i / 3];
          if (e.enabled && !e.external) {
            envelope_tick(e);
          }
        }
        tone_take_new_data(t);
        t.remaining = tone_period(t);
      }
    }
    emit(out);
  }
  emit(out);  // (a register write since the last change)
}

void Saa1099::update(StereoSynth& out, int host_time) {
  run_to(out, clock_for(std::min(host_time, frame_length_)));
}

void Saa1099::end_frame(StereoSynth& out) {
  const auto total = static_cast<std::int64_t>(frame_length_) * chip_clock_ + carry_;
  run_to(out, total / host_clock_);
  carry_ = total % host_clock_;
  clock_ = 0;
}

void Saa1099::sync_state(emu::StateArchive& ar) {
  ar.section("SAA1099", 1, [&] {
    ar.sync_array("registers", std::span(registers_));
    ar.sync("address", address_);
    ar.sync("sync", sync_);
    ar.sync("enabled", enabled_);
    for (std::size_t i = 0; i < 6; ++i) {
      auto& t = tones_[i];
      const auto k = "tone" + std::to_string(i) + "_";
      ar.sync(k + "level", t.level);
      ar.sync(k + "remaining", t.remaining);
      ar.sync(k + "octave", t.octave);
      ar.sync(k + "offset", t.offset);
      ar.sync(k + "next_octave", t.next_octave);
      ar.sync(k + "next_offset", t.next_offset);
      ar.sync(k + "new_data", t.new_data);
      ar.sync(k + "ignore_offset", t.ignore_offset);
      auto& c = channels_[i];
      const auto ck = "channel" + std::to_string(i) + "_";
      ar.sync(ck + "left", c.left);
      ar.sync(ck + "right", c.right);
      ar.sync(ck + "tone", c.tone);
      ar.sync(ck + "noise", c.noise);
    }
    for (std::size_t i = 0; i < 2; ++i) {
      auto& n = noises_[i];
      const auto k = "noise" + std::to_string(i) + "_";
      ar.sync(k + "lfsr", n.lfsr);
      ar.sync(k + "source", n.source);
      ar.sync(k + "remaining", n.remaining);
      auto& e = envelopes_[i];
      const auto ek = "envelope" + std::to_string(i) + "_";
      ar.sync(ek + "enabled", e.enabled);
      ar.sync(ek + "external", e.external);
      ar.sync(ek + "invert_right", e.invert_right);
      ar.sync(ek + "looping", e.looping);
      ar.sync(ek + "ended", e.ended);
      ar.sync(ek + "new_data", e.new_data);
      ar.sync(ek + "shape", e.shape);
      ar.sync(ek + "phases", e.phases);
      ar.sync(ek + "phase", e.phase);
      ar.sync(ek + "position", e.position);
      ar.sync(ek + "resolution", e.resolution);
      ar.sync(ek + "next_data", e.next_data);
      ar.sync(ek + "left", e.left);
      ar.sync(ek + "right", e.right);
    }
    ar.sync("clock", clock_);
    ar.sync("carry", carry_);
    ar.sync("last_l", last_l_);
    ar.sync("last_r", last_r_);
  });
}

} // namespace vitrine::devices

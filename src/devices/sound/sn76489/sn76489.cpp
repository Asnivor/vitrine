// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: b2 by Tom Seddon (github.com/tom-seddon/b2) @ 2cd8e53a8a, src/beeb/src/SN76489.cpp, GPL-3.0

#include "devices/sound/sn76489/sn76489.h"

#include <span>

namespace vitrine::devices {

void Sn76489::set_variant(int feedback, int width, bool zero_is_1024) {
  feedback_ = static_cast<std::uint16_t>(feedback != 0 ? feedback : 0x0003);
  width_ = width >= 2 && width <= 16 ? width : 15;
  zero_is_1024_ = zero_is_1024;
  noise_seed_ = static_cast<std::uint16_t>(1 << (width_ - 1));
}

void Sn76489::reset(bool tone) {
  ch_ = {};
  reg_ = 0;
  noise_seed_ = static_cast<std::uint16_t>(1 << (width_ - 1));
  noise_toggle_ = 1;
  panning_ = 0xFF;
  if (!tone) {
    for (auto& c : ch_) {
      c.vol = 0;
    }
  }
  refresh_levels();
}

void Sn76489::set_volume(int volume) {
  volume_ = volume;
  refresh_levels();
}

void Sn76489::set_channel_gain(int channel, int percent) {
  gain_[static_cast<std::size_t>(channel & 3)] = percent;
}

void Sn76489::refresh_levels() {
  // 2 dB a step below the loudest (15); 0 is off: 3170 * 10^(-(15 - v) / 10), in integers so the mix is
  // the same everywhere. At full volume a channel peaks near 7000, so all four fit 16 bits.
  static constexpr std::array<int, 16> kLevel = {0,   126, 159,  200,  252,  317,  399,  502,
                                                 632, 796, 1002, 1262, 1589, 2000, 2518, 3170};
  for (std::size_t v = 0; v < 16; ++v) {
    level_[v] = kLevel[v] * volume_ * 22 / 1000;
  }
}

std::array<std::uint8_t, 11> Sn76489::restore_bytes() const {
  std::array<std::uint8_t, 11> r{};
  std::size_t n = 0;
  for (int c = 0; c < 3; ++c) {
    const int p = period(c);
    r[n++] = static_cast<std::uint8_t>(0x80 | (c << 5) | (p & 0x0F));
    r[n++] = static_cast<std::uint8_t>((p >> 4) & 0x3F);
    r[n++] = static_cast<std::uint8_t>(0x90 | (c << 5) | attenuation(c));
  }
  r[n++] = static_cast<std::uint8_t>(0xE0 | (period(3) & 0x07));
  r[n] = static_cast<std::uint8_t>(0xF0 | attenuation(3));
  return r;
}

std::array<int, 4> Sn76489::outputs() const {
  std::array<int, 4> r{};
  for (std::size_t i = 0; i < 4; ++i) {
    r[i] = ch_[i].vol & ch_[i].mask;
  }
  return r;
}

int Sn76489::mix(unsigned channels) const {
  int sum = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    if ((channels >> i & 1) == 0) {
      continue;
    }
    sum += level_[static_cast<std::size_t>(ch_[i].vol & ch_[i].mask)] * gain_[i] / 100;
  }
  return sum;
}

void Sn76489::tick(bool write_enabled, std::uint8_t value, StereoSynth& out, std::uint32_t time) {
  // the output is what the counters held as the tick began (b2's order)
  const int right = mix(panning_ & 0x0FU);
  const int left = panning_ >> 4 == (panning_ & 0x0F) ? right : mix(panning_ >> 4);
  if (left != last_out_[0] || right != last_out_[1]) {
    out.add_delta(time, left - last_out_[0], right - last_out_[1]);
    last_out_ = {left, right};
  }

  for (std::size_t i = 0; i < 3; ++i) {
    Channel& c = ch_[i];
    if (c.counter > 0) {
      --c.counter;
    }
    if (c.counter == 0) {
      c.mask = static_cast<std::uint8_t>(~c.mask);
      c.counter = period_of(c.freq);
    }
  }
  {
    Channel& c = ch_[3];
    if (c.counter > 0) {
      --c.counter;
    }
    if (c.counter == 0) {
      noise_toggle_ ^= 1;
      if (noise_toggle_ != 0) {
        c.mask = ((c.freq & 4) != 0 ? next_white() : next_periodic()) != 0 ? 0xFF : 0x00;
      }
      switch (c.freq & 3) {
      case 3: c.counter = period_of(ch_[2].freq); break;
      case 2: c.counter = 0x40; break;
      case 1: c.counter = 0x20; break;
      default: c.counter = 0x10; break;
      }
    }
  }

  if (write_enabled) {
    write(value);
  }
}

void Sn76489::write(std::uint8_t value) {
  if ((value & 0x80) != 0) {
    reg_ = static_cast<std::uint8_t>((value >> 4) & 7);
    const int v = value & 0x0F;
    Channel& c = ch_[static_cast<std::size_t>(reg_ >> 1)];
    if ((reg_ & 1) != 0) {
      c.vol = static_cast<std::uint8_t>(v ^ 0x0F);
    } else {
      c.freq = static_cast<std::uint16_t>((c.freq & ~0x0F) | v);
      if (reg_ == 6) {
        noise_seed_ = static_cast<std::uint16_t>(1 << (width_ - 1));
      }
    }
  } else {
    Channel& c = ch_[static_cast<std::size_t>(reg_ >> 1)];
    const int v = value & 0x3F;
    if ((reg_ & 1) != 0) {
      c.vol = static_cast<std::uint8_t>((v & 0x0F) ^ 0x0F);
    } else if (reg_ == 6) {
      c.freq = static_cast<std::uint16_t>(v);
      noise_seed_ = static_cast<std::uint16_t>(1 << (width_ - 1));
    } else {
      c.freq = static_cast<std::uint16_t>((c.freq & 0x0F) | (v << 4));
    }
  }
}

// The taps XORed into the top (the BBC's: bits 0 and 1, so (seed >> 1) ^ seed).
std::uint8_t Sn76489::next_white() {
  unsigned taps = noise_seed_ & feedback_;
  taps ^= taps >> 8;
  taps ^= taps >> 4;
  taps ^= taps >> 2;
  taps ^= taps >> 1;
  const unsigned mask = (1u << width_) - 1;
  noise_seed_ = static_cast<std::uint16_t>(((noise_seed_ & mask) >> 1) | ((taps & 1) << (width_ - 1)));
  return static_cast<std::uint8_t>(noise_seed_ & 1);
}

std::uint8_t Sn76489::next_periodic() {
  const auto result = static_cast<std::uint8_t>(noise_seed_ & 1);
  const unsigned mask = (1u << width_) - 1;
  noise_seed_ = static_cast<std::uint16_t>(((noise_seed_ >> 1) | (noise_seed_ << (width_ - 1))) & mask);
  return result;
}

void Sn76489::sync_state(emu::StateArchive& ar) {
  ar.section("SN76489", 2, [&] {
    for (auto& c : ch_) {
      ar.sync("freq", c.freq);
      ar.sync("vol", c.vol);
      ar.sync("counter", c.counter);
      ar.sync("mask", c.mask);
    }
    ar.sync("reg", reg_);
    ar.sync("noise_seed", noise_seed_);
    ar.sync("noise_toggle", noise_toggle_);
    if (ar.is_reading() && ar.section_version() < 2) { // both sides had the same
      panning_ = 0xFF;
      ar.sync("last_out", last_out_[0]);
      last_out_[1] = last_out_[0];
      return;
    }
    ar.sync("panning", panning_);
    ar.sync_array("last_out", std::span(last_out_));
  });
}

} // namespace vitrine::devices

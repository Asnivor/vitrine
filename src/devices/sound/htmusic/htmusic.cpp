// SPDX-License-Identifier: BSD-3-Clause
// Copyright-holders: Nigel Barnes (thanks to Darren Izzard)
// Derived from: MAME src/devices/bus/bbc/1mhzbus/m5000.cpp @ d0f1c15a0f6df2dd51a754cb46e6175b7079c8f2 (htmusic_device)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
//
// MAME steps the DSP a clock at a time; here a channel's eight steps are taken together, which is the same
// arithmetic in the same order (a host write lands between channels, at most 1.3 us from where it would).

#include "devices/sound/htmusic/htmusic.h"

#include <span>

namespace vitrine::devices {

namespace {

// The register addresses of register set c (channel * 2, plus 1 for the modulation set).
constexpr int chan(int c) { return ((c & 0x1E) >> 1) + ((c & 0x01) << 7) + 0x700; }

} // namespace

HtMusic::HtMusic() {
  // the 12-bit antilog as the Am6070 datasheet gives it, 2 * (2^(i/16) * ((i % 16) + 16.5) - 16.5), in integers
  for (int i = 0; i < 128; ++i) {
    antilog_[static_cast<std::size_t>(i)] =
        static_cast<std::uint16_t>((1 << (i >> 4)) * (2 * (i & 15) + 33) - 33);
  }
  reset();
}

void HtMusic::reset() {
  wave_ram_.fill(0);
  phase_.fill(0);
  sam_l_.fill(0);
  sam_r_.fill(0);
  counter_ = 0;
  modulate_ = false;
}

bool HtMusic::step_channel() {
  const int channel = (counter_ >> 3) & 0x0F;
  const int c = (channel << 1) + (modulate_ ? 1 : 0);
  const auto ram = [this](int a) { return wave_ram_[static_cast<std::size_t>(a & 0x7FF)]; };
  // step 0: the disable bit (bit 0 of the frequency's low byte)
  const bool disable = (ram(chan(c)) & 1) != 0;
  // step 2: the phase accumulator (forced to zero by the disable bit, as the hardware does it)
  std::uint8_t c4d = 0;
  auto& phase = phase_[static_cast<std::size_t>(channel)];
  if (disable) {
    phase = 0;
  } else {
    const std::uint32_t freq = static_cast<std::uint32_t>(ram(chan(c) + 0x20)) << 16 |
                               static_cast<std::uint32_t>(ram(chan(c) + 0x10)) << 8 |
                               static_cast<std::uint32_t>(ram(chan(c)) & 0x7E);
    const std::uint32_t sum = phase + freq;
    phase = sum & 0xFFFFFF;
    c4d = static_cast<std::uint8_t>(sum >> 24);  // the carry: "synchronisation" (the Wha instrument)
  }
  // step 5: the waveform's sample
  const int wavesel = ram(chan(c) + 0x50) >> 4;
  int sam = ram((wavesel << 7) + static_cast<int>(phase >> 17));
  // step 6: the amplitude, added in the log domain in one 8-bit adder. The sample's sign bit is 1 for positive;
  // the sum keeping its sign bit means underflow, clamped to zero.
  std::uint8_t sign = static_cast<std::uint8_t>(sam & 0x80);
  sam += ram(chan(c) + 0x60);
  if (((sign ^ sam) & 0x80) != 0) {
    sam &= 0x7F;
  } else {
    sam = 0;
  }
  // step 7: modulation, inversion (which doesn't affect modulation), antilog and pan
  const std::uint8_t ctl = ram(chan(c) + 0x70);
  modulate_ = (ctl & 0x20) != 0 && (sign != 0 || c4d != 0);
  if ((ctl & 0x10) != 0) {
    sign ^= 0x80;
  }
  const int linear = sign != 0 ? antilog_[static_cast<std::size_t>(sam)] : -antilog_[static_cast<std::size_t>(sam)];
  int pan = 0;
  switch (ctl & 0x0F) {
  case 8:
  case 9:
  case 10: pan = 6; break;
  case 11: pan = 5; break;
  case 12: pan = 4; break;
  case 13: pan = 3; break;
  case 14: pan = 2; break;
  case 15: pan = 1; break;
  default: pan = 0; break;
  }
  // (on the hardware a disabled channel isn't forced to zero; MAME does it, as harmless)
  sam_l_[static_cast<std::size_t>(channel)] = disable ? 0 : linear * pan / 6;
  sam_r_[static_cast<std::size_t>(channel)] = disable ? 0 : linear * (6 - pan) / 6;
  counter_ = static_cast<std::uint8_t>((counter_ + kClocksPerChannel) & 0x7F);
  return counter_ == 0;
}

int HtMusic::left() const {
  int sum = 0;
  for (const auto v : sam_l_) {
    sum += v;
  }
  return sum;
}

int HtMusic::right() const {
  int sum = 0;
  for (const auto v : sam_r_) {
    sum += v;
  }
  return sum;
}

void HtMusic::sync_state(emu::StateArchive& ar) {
  ar.sync_array("wave_ram", std::span(wave_ram_));
  ar.sync_array("phase", std::span(phase_));
  ar.sync("counter", counter_);
  ar.sync("modulate", modulate_);
  ar.sync_array("sam_l", std::span(sam_l_));
  ar.sync_array("sam_r", std::span(sam_r_));
}

} // namespace vitrine::devices

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/svision_sound/svision_sound.h"

namespace vitrine::devices {
namespace {

// How much of a wave is high, in eighths: 12.5%, 25%, 50% and 75%.
constexpr std::array<int, 4> kDutyEighths = {1, 2, 4, 6};
// The clocks between two steps of the noise's shift register. The last two repeat the pair before them.
constexpr std::array<int, 16> kNoiseDivisors = {8,    32,   64,    128,   256,   512,    1024,  2048,
                                                4096, 8192, 16384, 32768, 65536, 131072, 65536, 131072};
constexpr int kLoudest = 15;

} // namespace

void SvisionSound::reset() {
  channels_ = {};
  noise_ = {};
  sample_ = {};
  // The levels stay: the next clock takes the synthesiser from them to silence.
}

void SvisionSound::write_channel(int channel, int reg, std::uint8_t value) {
  Channel& ch = channels_[static_cast<std::size_t>(channel & 1)];
  switch (reg & 3) {
  case 0: // either half of the frequency starts the wave again
    ch.frequency = (ch.frequency & 0x700) | value;
    ch.position = 0;
    break;
  case 1:
    ch.frequency = (ch.frequency & 0x0FF) | ((value & 0x07) << 8);
    ch.position = 0;
    break;
  case 2:
    ch.always_on = (value & 0x40) != 0;
    ch.duty = (value >> 4) & 3;
    ch.volume = value & 0x0F;
    break;
  default:
    ch.length = value + 1;
    break;
  }
}

void SvisionSound::write_sample(int reg, std::uint8_t value) {
  switch (reg) {
  case 0:
    sample_.address = static_cast<std::uint16_t>((sample_.address & 0xFF00) | value);
    break;
  case 1:
    sample_.address = static_cast<std::uint16_t>((sample_.address & 0x00FF) | (value << 8));
    break;
  case 2:
    sample_.length = value;
    break;
  case 3:
    sample_.divisor = 256 << (value & 3);
    sample_.right = (value & 0x04) != 0;
    sample_.left = (value & 0x08) != 0;
    sample_.bank = (value >> 4) & 7;
    break;
  default:
    // The chip counts in the registers themselves: a second start goes on where the first ended, and its length is
    // 0, the longest.
    sample_.on = (value & 0x80) != 0;
    sample_.level = 0;
    if (sample_.on) {
      sample_.nibbles = (sample_.length != 0 ? sample_.length : 0x100) * 32;
      sample_.length = 0;
      sample_.timer = sample_.divisor;
    }
    break;
  }
}

void SvisionSound::write_noise(int reg, std::uint8_t value) {
  switch (reg) {
  case 0:
    noise_.volume = value & 0x0F;
    noise_.divisor = kNoiseDivisors[static_cast<std::size_t>(value >> 4)];
    noise_.timer = std::min(noise_.timer, noise_.divisor);
    break;
  case 1:
    noise_.length = value + 1;
    break;
  default:
    noise_.wide = (value & 0x01) != 0;
    noise_.always_on = (value & 0x02) != 0;
    noise_.right = (value & 0x04) != 0;
    noise_.left = (value & 0x08) != 0;
    noise_.enabled = (value & 0x10) != 0;
    noise_.shift = 0x7FFF;
    break;
  }
}

void SvisionSound::step_waves() {
  for (Channel& ch : channels_) {
    if (++ch.position >= (ch.frequency + 1) * 32) {
      ch.position = 0;
    }
  }
  if (--noise_.timer <= 0) {
    noise_.timer = noise_.divisor;
    const int shift = noise_.shift;
    // Fifteen bits tapped at the last two, or cut down to seven.
    const int bit = noise_.wide ? ((shift >> 14) ^ (shift >> 13)) & 1 : ((shift >> 6) ^ (shift >> 5)) & 1;
    noise_.shift = static_cast<std::uint16_t>(((shift << 1) | bit) & 0x7FFF);
  }
}

int SvisionSound::channel_level(const Channel& channel) {
  if (!channel.always_on && channel.length == 0) {
    return 0;
  }
  const int high = (channel.frequency + 1) * 4 * kDutyEighths[static_cast<std::size_t>(channel.duty)];
  return channel.position < high ? channel.volume : 0;
}

int SvisionSound::noise_level() const {
  if (!noise_.enabled || (!noise_.always_on && noise_.length == 0)) {
    return 0;
  }
  return ((noise_.shift >> (noise_.wide ? 14 : 6)) & 1) != 0 ? noise_.volume : 0;
}

int SvisionSound::left() const {
  return std::min(kLoudest,
                  channel_level(channels_[1]) + (noise_.left ? noise_level() : 0) + (sample_.left ? sample_.level : 0));
}

int SvisionSound::right() const {
  return std::min(kLoudest, channel_level(channels_[0]) + (noise_.right ? noise_level() : 0) +
                                (sample_.right ? sample_.level : 0));
}

void SvisionSound::put_levels(StereoSynth& out, int time) {
  const int new_left = left() * kLevelPerUnit * volume_ / 100;
  const int new_right = right() * kLevelPerUnit * volume_ / 100;
  if (new_left != left_level_ || new_right != right_level_) {
    out.add_delta(static_cast<std::uint32_t>(time), new_left - left_level_, new_right - right_level_);
    left_level_ = new_left;
    right_level_ = new_right;
  }
}

void SvisionSound::length_tick() {
  for (Channel& ch : channels_) {
    ch.length = std::max(0, ch.length - 1);
  }
  noise_.length = std::max(0, noise_.length - 1);
}

void SvisionSound::sync_state(emu::StateArchive& archive) {
  archive.section("svision_sound", 1, [&] {
    archive.sync("left_level", left_level_);
    archive.sync("right_level", right_level_);
    for (Channel& ch : channels_) {
      archive.sync("channel_frequency", ch.frequency);
      archive.sync("channel_position", ch.position);
      archive.sync("channel_always_on", ch.always_on);
      archive.sync("channel_duty", ch.duty);
      archive.sync("channel_volume", ch.volume);
      archive.sync("channel_length", ch.length);
    }
    archive.sync("noise_volume", noise_.volume);
    archive.sync("noise_divisor", noise_.divisor);
    archive.sync("noise_timer", noise_.timer);
    archive.sync("noise_length", noise_.length);
    archive.sync("noise_enabled", noise_.enabled);
    archive.sync("noise_left", noise_.left);
    archive.sync("noise_right", noise_.right);
    archive.sync("noise_always_on", noise_.always_on);
    archive.sync("noise_wide", noise_.wide);
    archive.sync("noise_shift", noise_.shift);
    archive.sync("sample_address", sample_.address);
    archive.sync("sample_length", sample_.length);
    archive.sync("sample_divisor", sample_.divisor);
    archive.sync("sample_timer", sample_.timer);
    archive.sync("sample_nibbles", sample_.nibbles);
    archive.sync("sample_bank", sample_.bank);
    archive.sync("sample_left", sample_.left);
    archive.sync("sample_right", sample_.right);
    archive.sync("sample_on", sample_.on);
    archive.sync("sample_byte", sample_.byte);
    archive.sync("sample_level", sample_.level);
  });
}

} // namespace vitrine::devices

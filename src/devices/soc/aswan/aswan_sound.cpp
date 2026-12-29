// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) Sour
// Derived from: Mesen2 @ b9fa69ddc6 Core/WS/APU/{WsApu.cpp,WsApuCh1.h,WsApuCh2.h,WsApuCh3.h,WsApuCh4.h,WsHyperVoice.h}
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "devices/soc/aswan/aswan_sound.h"

#include <algorithm>
#include <limits>
#include <type_traits>

namespace vitrine::devices {
namespace {

constexpr unsigned kFrequencyBits = 0x07FF;

// The clocks of a sample at which things are done; the DMA has the first of them.
constexpr int kVoiceAt = 122;
constexpr int kFirstChannelAt = 123;
constexpr int kMixAt = 127;

} // namespace

void AswanSound::power_on() {
  phase_ = 0;
  channels_ = {};
  voice_ = {};
  control_ = output_ = waves_ = samples_ = test_ = 0;
  slide_by_ = slide_period_ = slide_timer_ = 0;
  slide_clocks_ = 0;
  noise_ = 0;
  shift_ = 0;
  speaker_ = speaker_now_ = loudest();
  level_ = {};
}

void AswanSound::skip_boot() {
  if (kind_ == AswanKind::Aswan) {
    constexpr std::uint16_t kChime = 0x07E6;
    channels_[0].frequency = channels_[1].frequency = kChime;
  }
}

void AswanSound::press_volume() {
  if (!headphones_) {
    speaker_now_ = speaker_now_ == 0 ? loudest() : static_cast<std::uint8_t>(speaker_now_ - 1);
  }
}

// ---- time ----

bool AswanSound::clock() {
  for (std::size_t index = 0; index < channels_.size(); ++index) {
    if ((control_ >> index & 1) == 0) {
      continue;
    }
    constexpr std::size_t kSlides = 2, kHasNoise = 3;
    if (index == kSlides && (control_ & kSlide) != 0) {
      slide();
    }
    Channel& channel = channels_[index];
    if (channel.timer != 0) {
      --channel.timer;
      continue;
    }
    channel.timer = static_cast<std::uint16_t>(kFrequencyBits - channel.frequency);
    channel.position = (channel.position + 1) & 31;
    if (index == kHasNoise && (noise_ & 0x10) != 0) {
      turn_noise();
    }
  }
  const int phase = phase_;
  phase_ = (phase_ + 1) % kSampleClocks;
  if (phase < kVoiceAt) {
    return false;
  }
  if (phase == kVoiceAt) {
    clock_voice();
  } else if (phase < kMixAt) {
    set_level(static_cast<std::size_t>(phase - kFirstChannelAt));
  } else {
    mix();
  }
  return phase == kMixAt;
}

void AswanSound::slide() {
  constexpr std::uint16_t kEvery = 0x2000;
  constexpr unsigned kSlideBits = 0x0FFF; // a bit more than can be written
  const bool quick = (test_ & 0x02) != 0;
  if (++slide_clocks_ < kEvery && !quick) {
    return;
  }
  slide_clocks_ = 0;
  if (slide_timer_ != 0) {
    --slide_timer_;
    return;
  }
  slide_timer_ = slide_period_;
  std::uint16_t& frequency = channels_[2].frequency;
  frequency = static_cast<std::uint16_t>((frequency + static_cast<std::int8_t>(slide_by_)) & kSlideBits);
}

void AswanSound::turn_noise() {
  constexpr std::array<std::uint8_t, 8> kTaps = {14, 10, 13, 4, 8, 6, 9, 11};
  const unsigned bit = (shift_ >> 7 ^ shift_ >> kTaps[noise_ & 7] ^ 1) & 1;
  shift_ = static_cast<std::uint16_t>((shift_ << 1 | bit) & 0x7FFF);
}

unsigned AswanSound::step_of(std::size_t channel) const {
  if ((test_ & 0x80) != 0) {
    return 4;
  }
  if ((test_ & 0x40) != 0) {
    return 2;
  }
  const unsigned position = channels_[channel].position;
  const std::size_t address = waves_ * std::size_t{64} + channel * 16 + position / 2;
  return ram_[address] >> ((position & 1) * 4) & 0x0F;
}

void AswanSound::set_level(std::size_t index) {
  Channel& channel = channels_[index];
  constexpr std::size_t kTakesSamples = 1, kHasNoise = 3;
  if (index == kTakesSamples && (control_ & kSamples) != 0) {
    const auto side = [&](unsigned bits) {
      return (bits & 1) != 0 ? channel.volume : (bits & 2) != 0 ? channel.volume / 2 : 0;
    };
    channel.right = side(samples_);
    channel.left = side(samples_ >> 2U);
    return;
  }
  if ((control_ >> index & 1) == 0) {
    channel.left = channel.right = 0;
    return;
  }
  const bool noise = index == kHasNoise && (control_ & kNoise) != 0;
  const unsigned step = !noise ? step_of(index) : (shift_ & 1) != 0 ? 15 : 0;
  channel.left = static_cast<int>((channel.volume >> 4) * step);
  channel.right = static_cast<int>((channel.volume & 15) * step);
}

// ---- the voice ----

void AswanSound::clock_voice() {
  if ((voice_.control & 0x80) == 0) {
    return;
  }
  if (voice_.timer != 0) {
    --voice_.timer;
    return;
  }
  constexpr std::array<std::uint8_t, 8> kEvery = {0, 1, 2, 3, 4, 5, 7, 11};
  voice_.timer = kEvery[voice_.control >> 4 & 7];
  voice_.left_out = scaled(voice_.left);
  voice_.right_out = scaled(voice_.right);
}

std::int16_t AswanSound::scaled(std::uint8_t sample) const {
  const int shift = voice_.control & 3;
  switch (voice_.control >> 2 & 3) {
  case 0:
    return static_cast<std::int16_t>((sample << 8) >> shift);
  case 1:
    return static_cast<std::int16_t>(((sample - 0x100) * 0x100) >> shift);
  case 2:
    return static_cast<std::int16_t>((static_cast<std::int8_t>(sample) * 0x100) >> shift);
  default:
    return static_cast<std::int16_t>(static_cast<std::int8_t>(sample) * 0x100);
  }
}

void AswanSound::take_stereo(std::uint8_t sample) {
  (voice_.right_is_next ? voice_.right : voice_.left) = sample;
  voice_.right_is_next = !voice_.right_is_next;
}

void AswanSound::take_sample(std::uint8_t value, bool for_voice) {
  if (!for_voice) {
    channels_[1].volume = value;
    return;
  }
  const unsigned sides = voice_.routing >> 5 & 3;
  if (sides == 0) {
    take_stereo(value);
    return;
  }
  if (sides != 2) {
    voice_.left = value;
  }
  if (sides != 1) {
    voice_.right = value;
  }
}

// ---- what comes out ----

void AswanSound::mix() {
  int left = 0;
  int right = 0;
  for (const Channel& channel : channels_) {
    left += channel.left;
    right += channel.right;
  }
  if ((test_ & 0x20) != 0) {
    left = right = channels_[1].volume * 5 & 0x3FF;
  }
  constexpr int kSpeakerOn = 0x01, kHeadphonesOn = 0x08;
  level_ = {};
  if (headphones_) {
    if ((output_ & kHeadphonesOn) == 0) {
      return;
    }
    left *= 32;
    right *= 32;
    if ((voice_.control & 0x80) != 0) {
      left += voice_.left_out;
      right += voice_.right_out;
    }
    constexpr int kMost = std::numeric_limits<std::int16_t>::max();
    level_ = {std::clamp(left, -kMost - 1, kMost), std::clamp(right, -kMost - 1, kMost)};
  } else if ((output_ & kSpeakerOn) != 0) {
    const int both = ((left + right) >> (output_ >> 1 & 3) & 0xFF) * 128 * speaker_now_ / loudest();
    level_ = {both, both};
  }
}

// ---- ports ----

std::uint8_t AswanSound::read(unsigned port) const {
  const auto low = [](int value) { return static_cast<std::uint8_t>(value & 0xFF); };
  int left = 0;
  int right = 0;
  for (const Channel& channel : channels_) {
    left += channel.left;
    right += channel.right;
  }
  if (port >= 0x80 && port < 0x88) {
    const int frequency = channels_[(port - 0x80) / 2].frequency;
    return low((port & 1) != 0 ? frequency >> 8 : frequency);
  }
  switch (port) {
  case 0x6A:
    return voice_.control;
  case 0x6B:
    return voice_.routing;
  case 0x88:
  case 0x89:
  case 0x8A:
  case 0x8B:
    return channels_[port & 3].volume;
  case 0x8C:
    return slide_by_;
  case 0x8D:
    return slide_period_;
  case 0x8E:
    return noise_;
  case 0x8F:
    return waves_;
  case 0x90:
    return control_;
  case 0x91:
    return static_cast<std::uint8_t>(output_ | (headphones_ ? 0x80 : 0));
  case 0x92:
    return low(shift_);
  case 0x93:
    return low(shift_ >> 8);
  case 0x94:
    return samples_;
  case 0x95:
    return test_;
  case 0x96:
    return low(right);
  case 0x97:
    return low(right >> 8);
  case 0x98:
    return low(left);
  case 0x99:
    return low(left >> 8);
  case 0x9A:
    return low(left + right);
  case 0x9B:
    return low((left + right) >> 8);
  case 0x9E:
    return kind_ == AswanKind::Aswan ? std::uint8_t{0x90} : speaker_;
  default:
    return kind_ == AswanKind::Aswan ? 0x90 : 0;
  }
}

void AswanSound::write(unsigned port, std::uint8_t value) {
  const auto put_low = [value](auto& to) {
    to = static_cast<std::remove_reference_t<decltype(to)>>((to & 0xFF00) | value);
  };
  const auto put_high = [](auto& to, unsigned high) {
    to = static_cast<std::remove_reference_t<decltype(to)>>((to & 0x00FF) | high << 8);
  };
  if (port >= 0x80 && port < 0x88) {
    std::uint16_t& frequency = channels_[(port - 0x80) / 2].frequency;
    if ((port & 1) != 0) {
      put_high(frequency, value & 7U);
    } else {
      put_low(frequency);
    }
    return;
  }
  switch (port) {
  case 0x64:
    put_low(voice_.left_out);
    break;
  case 0x65:
    put_high(voice_.left_out, value);
    break;
  case 0x66:
    put_low(voice_.right_out);
    break;
  case 0x67:
    put_high(voice_.right_out, value);
    break;
  case 0x69:
    take_stereo(value);
    break;
  case 0x6A:
    voice_.control = value;
    break;
  case 0x6B:
    if ((value & 0x10) != 0) {
      voice_.right_is_next = false;
    }
    voice_.routing = value & 0x6F;
    break;
  case 0x88:
  case 0x89:
  case 0x8A:
  case 0x8B:
    channels_[port & 3].volume = value;
    break;
  case 0x8C:
    slide_by_ = value;
    break;
  case 0x8D:
    slide_period_ = value & 0x1F;
    break;
  case 0x8E:
    noise_ = value & 0x17;
    if ((value & 0x08) != 0) {
      shift_ = 0;
    }
    break;
  case 0x8F:
    waves_ = value;
    break;
  case 0x90:
    control_ = value & 0xEF;
    break;
  case 0x91:
    output_ = value & 0x0F;
    break;
  case 0x94:
    samples_ = value & 0x0F;
    break;
  case 0x95:
    test_ = value;
    break;
  case 0x9E:
    if (kind_ != AswanKind::Aswan) {
      speaker_ = speaker_now_ = value & 3;
    }
    break;
  default:
    break;
  }
}

void AswanSound::sync_state(emu::StateArchive& archive) {
  archive.section("aswan_sound", 1, [&] {
    archive.sync("phase", phase_);
    for (Channel& channel : channels_) {
      archive.sync("frequency", channel.frequency);
      archive.sync("timer", channel.timer);
      archive.sync("position", channel.position);
      archive.sync("volume", channel.volume);
      archive.sync("left", channel.left);
      archive.sync("right", channel.right);
    }
    archive.sync("voice_control", voice_.control);
    archive.sync("voice_routing", voice_.routing);
    archive.sync("voice_timer", voice_.timer);
    archive.sync("voice_left", voice_.left);
    archive.sync("voice_right", voice_.right);
    archive.sync("voice_right_is_next", voice_.right_is_next);
    archive.sync("voice_left_out", voice_.left_out);
    archive.sync("voice_right_out", voice_.right_out);
    archive.sync("control", control_);
    archive.sync("output", output_);
    archive.sync("waves", waves_);
    archive.sync("samples", samples_);
    archive.sync("test", test_);
    archive.sync("slide_by", slide_by_);
    archive.sync("slide_period", slide_period_);
    archive.sync("slide_timer", slide_timer_);
    archive.sync("slide_clocks", slide_clocks_);
    archive.sync("noise", noise_);
    archive.sync("shift", shift_);
    archive.sync("speaker", speaker_);
    archive.sync("speaker_now", speaker_now_);
    archive.sync("level_left", level_.left);
    archive.sync("level_right", level_.right);
  });
}

} // namespace vitrine::devices

// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/dsp/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/sound/s_dsp/s_dsp.h"

#include "devices/sound/s_dsp/gaussian_table.h"

#include <algorithm>
#include <limits>

namespace vitrine::devices {

namespace {

constexpr int kEnvelopeTop = 0x7FF;
constexpr unsigned kCounterPeriod = 0x7800;
constexpr unsigned kAlways = 31; // of the rates
constexpr unsigned kLastPlace = 0x7FFF;
constexpr unsigned kFourSamples = 0x4000;
constexpr unsigned kBlockSize = 9;
constexpr std::uint8_t kNoteDelay = 5;

// The registers of the whole chip: the high digit goes with C and D, the low ones.
enum Register : unsigned {
  kLevel = 0x08,
  kTop = 0x09,
  kVolumeLeft = 0x0C,
  kFeedback = 0x0D,
  kVolumeRight = 0x1C,
  kEchoLeft = 0x2C,
  kModulated = 0x2D,
  kEchoRight = 0x3C,
  kNoisy = 0x3D,
  kKeyOn = 0x4C,
  kEchoing = 0x4D,
  kKeyOff = 0x5C,
  kDirectory = 0x5D,
  kFlags = 0x6C,
  kEchoPage = 0x6D,
  kEnded = 0x7C,
  kDelay = 0x7D
};

int clip(int value) {
  return std::clamp<int>(value, std::numeric_limits<std::int16_t>::min(), std::numeric_limits<std::int16_t>::max());
}
int wrap(int value) { return static_cast<std::int16_t>(value & 0xFFFF); }
std::uint8_t low8(unsigned value) { return static_cast<std::uint8_t>(value & 0xFF); }
std::uint16_t low16(unsigned value) { return static_cast<std::uint16_t>(value & 0xFFFF); }

// Samples between two events of each rate, and how the counters of the rates lie to each other.
constexpr std::array<std::uint16_t, 32> kRates = {0,   2048, 1536, 1280, 1024, 768, 640, 512, 384, 320, 256,
                                                  192, 160,  128,  96,   80,   64,  48,  40,  32,  24,  20,
                                                  16,  12,   10,   8,    6,    5,   4,   3,   2,   1};
constexpr std::array<std::uint16_t, 3> kRateOffsets = {536, 0, 1040};

// Nine stages of a voice are spread over the steps, each voice three steps after the one before, so in every step up to
// three voices are worked on. The first voice begins earlier than its place would say, and its third stage has three
// parts.
struct Turn {
  std::int8_t stage = 0;
  std::int8_t voice = 0;
};
constexpr int kFetchByte = 10;
constexpr int kFinish = 11;
constexpr int kPitchHigh = 12;

consteval std::array<std::array<Turn, 3>, SDsp::kSteps> make_turns() {
  std::array<std::array<Turn, 3>, SDsp::kSteps> turns{};
  const auto put = [&turns](int step, int stage, int voice) {
    for (Turn& turn : turns[static_cast<std::size_t>((step + SDsp::kSteps) % SDsp::kSteps)]) {
      if (turn.stage == 0) {
        turn = {static_cast<std::int8_t>(stage), static_cast<std::int8_t>(voice)};
        return;
      }
    }
    throw "a step has three turns";
  };
  for (int voice = 0; voice < 8; ++voice) {
    for (int stage = 9; stage > 3; --stage) {
      put(3 * voice + stage - 5, stage, voice);
    }
    if (voice > 0) {
      put(3 * voice - 2, 3, voice);
      put(3 * voice - 3, 2, voice);
    }
  }
  put(17, 1, 0);
  put(20, 1, 1);
  for (int voice = 2; voice < 8; ++voice) {
    put(3 * voice - 7, 1, voice);
  }
  put(21, 2, 0);
  put(22, kPitchHigh, 0);
  put(25, kFetchByte, 0);
  put(30, kFinish, 0);
  return turns;
}
constexpr auto kTurns = make_turns();

} // namespace

// Silent, muted, and the echo doesn't write.
SDsp::SDsp(std::span<std::uint8_t, kMemorySize> memory) : memory_(memory) { registers_[kFlags] = 0xE0; }

void SDsp::reset() { *this = SDsp(memory_); }

void SDsp::write(unsigned address, std::uint8_t value) {
  address &= 0x7F;
  registers_[address] = value;
  const auto level = static_cast<std::int8_t>(value);
  Voice& voice = voices_[address >> 4];
  switch (address & 0x0F) {
  case 0x0:
  case 0x1:
    voice.volume[address & 1] = level;
    return;
  case 0x2:
    voice.pitch = low16((voice.pitch & 0x3F00U) | value);
    return;
  case 0x3:
    voice.pitch = low16((voice.pitch & 0xFFU) | (value & 0x3FU) << 8);
    return;
  case 0x4:
    voice.source = value;
    return;
  case 0x5:
    voice.adsr0 = value;
    return;
  case 0x6:
    voice.adsr1 = value;
    return;
  case 0x7:
    voice.gain = value;
    return;
  case 0x8:
    level_ = value;
    return;
  case 0x9:
    top_ = value;
    return;
  case 0xF:
    taps_[address >> 4] = level;
    return;
  default:
    break;
  }
  switch (address) {
  case kVolumeLeft:
    volume_[0] = level;
    break;
  case kVolumeRight:
    volume_[1] = level;
    break;
  case kEchoLeft:
    echo_volume_[0] = level;
    break;
  case kEchoRight:
    echo_volume_[1] = level;
    break;
  case kKeyOn:
    key_latch_ = value;
    break;
  case kKeyOff:
    key_off_ = value;
    break;
  case kFlags:
    noise_rate_ = value & 0x1F;
    echo_fixed_ = (value & 0x20) != 0;
    muted_ = (value & 0x40) != 0;
    silent_ = (value & 0x80) != 0;
    break;
  case kEnded: // cleared by anything
    ended_ = 0;
    registers_[kEnded] = 0;
    break;
  case kFeedback:
    feedback_ = level;
    break;
  case kModulated: // the first voice has none before it
    modulated_ = value & 0xFE;
    break;
  case kNoisy:
    noisy_ = value;
    break;
  case kEchoing:
    echoing_ = value;
    break;
  case kDirectory:
    directory_ = value;
    break;
  case kEchoPage:
    echo_page_ = value;
    break;
  case kDelay:
    delay_ = value & 0x0F;
    break;
  default:
    break;
  }
}

bool SDsp::step() {
  constexpr int kKeyStep = 30;
  constexpr int kSampleStep = 27;
  const int step = step_;
  if (step == kKeyStep) {
    take_keys(); // before the first voice's third stage ends
  }
  for (const Turn& turn : kTurns[step_]) {
    if (turn.stage != 0) {
      const auto number = static_cast<std::size_t>(turn.voice);
      run_voice(turn.stage, voices_[number], number);
    }
  }
  run_common(step);
  step_ = low8((step_ + 1U) % kSteps);
  return step == kSampleStep;
}

// ---- a voice ----
void SDsp::run_voice(int stage, Voice& voice, std::size_t number) {
  switch (stage) {
  case 1:
    entry_ = low16((static_cast<unsigned>(now_directory_) << 8) + (static_cast<unsigned>(now_source_) << 2));
    now_source_ = voice.source;
    break;
  case 2:
    read_directory(voice);
    break;
  case 3:
    pitch_ = low16(pitch_ | (voice.pitch & 0x3F00U));
    read_block(voice);
    make_sample(voice, number);
    break;
  case kPitchHigh:
    pitch_ = low16(pitch_ | (voice.pitch & 0x3F00U));
    break;
  case kFetchByte:
    read_block(voice);
    break;
  case kFinish:
    make_sample(voice, number);
    break;
  case 4:
    unpack(voice);
    mix(voice, number, 0);
    break;
  case 5:
    mix(voice, number, 1);
    if (voice.looped) {
      ended_ = low8(ended_ | 1U << number);
    }
    if (voice.starting == kNoteDelay) {
      ended_ = low8(ended_ & ~(1U << number));
    }
    break;
  case 6:
    top_ = low8(static_cast<unsigned>(output_ >> 8));
    break;
  case 7:
    registers_[kEnded] = ended_;
    level_ = voice.level;
    break;
  case 8:
    registers_[number << 4 | kTop] = top_;
    break;
  default:
    registers_[number << 4 | kLevel] = level_;
    break;
  }
}

// The directory has two addresses for a sample: its beginning, and where it goes on after its end.
void SDsp::read_directory(const Voice& voice) {
  const unsigned at = entry_ + (voice.starting == 0 ? 2U : 0U);
  next_block_ = low16(static_cast<unsigned>(peek(at + 1)) << 8 | peek(at));
  now_adsr0_ = voice.adsr0;
  pitch_ = voice.pitch & 0xFF;
}

void SDsp::read_block(const Voice& voice) {
  packed_ = peek(static_cast<unsigned>(voice.block) + voice.in_block);
  header_ = peek(voice.block);
}

void SDsp::make_sample(Voice& voice, std::size_t number) {
  if (has(now_modulated_, number)) { // by the voice before
    pitch_ = low16(static_cast<unsigned>(pitch_ + ((output_ >> 5) * pitch_ >> 10)) & 0x7FFF);
  }
  if (voice.starting != 0) {
    if (voice.starting == kNoteDelay) {
      voice.block = next_block_;
      voice.in_block = 1;
      voice.next = 0;
      header_ = 0;
    }
    voice.envelope = 0;
    voice.unclipped = 0;
    --voice.starting;
    voice.place = (voice.starting & 3) != 0 ? kFourSamples : 0; // unpacks in three of the five
    pitch_ = 0;
  }
  const int raw = has(now_noisy_, number) ? wrap(noise_ << 1) : interpolate(voice);
  output_ = (raw * voice.envelope >> 11) & ~1;
  voice.level = low8(static_cast<unsigned>(voice.envelope) >> 4);

  constexpr unsigned kEndWithoutLoop = 1;
  if (silent_ || (header_ & 3) == kEndWithoutLoop) {
    voice.phase = Envelope::Release;
    voice.envelope = 0;
  }
  if (second_) {
    if (has(keyed_off_, number)) {
      voice.phase = Envelope::Release;
    }
    if (has(keyed_on_, number)) {
      voice.starting = kNoteDelay;
      voice.phase = Envelope::Attack;
    }
  }
  if (voice.starting == 0) {
    run_envelope(voice);
  }
}

void SDsp::unpack(Voice& voice) {
  voice.looped = false;
  if (voice.place >= kFourSamples) {
    unpack_four(voice);
    voice.in_block = low8(voice.in_block + 2U);
    if (voice.in_block >= kBlockSize) {
      voice.block = low16(voice.block + kBlockSize);
      if ((header_ & 1) != 0) {
        voice.block = next_block_;
        voice.looped = true;
      }
      voice.in_block = 1;
    }
  }
  voice.place = low16(std::min((voice.place & (kFourSamples - 1)) + pitch_, kLastPlace));
}

// Two bytes are four samples of four bits, each the difference to what one of four filters expects.
void SDsp::unpack_four(Voice& voice) {
  const unsigned bytes = static_cast<unsigned>(packed_) << 8 | peek(voice.block + voice.in_block + 1U);
  const int scale = header_ >> 4;
  const int filter = header_ >> 2 & 3;
  constexpr int kLastScale = 12;
  const auto before = [&voice](std::size_t back) { return int{voice.samples[(voice.next + kKept - back) % kKept]}; };
  for (int shift = 12; shift >= 0; shift -= 4) {
    const int digit = static_cast<int>((bytes >> shift & 15) ^ 8) - 8;
    int value = scale <= kLastScale ? digit * (1 << scale) >> 1 : (digit < 0 ? -0x800 : 0);
    const int first = before(1);
    const int second = before(2) >> 1;
    switch (filter) {
    case 1:
      value += (first >> 1) + (-first >> 5);
      break;
    case 2:
      value += first - second + (second >> 4) + (first * -3 >> 6);
      break;
    case 3:
      value += first - second + (first * -13 >> 7) + (second * 3 >> 4);
      break;
    default:
      break;
    }
    voice.samples[voice.next] = static_cast<std::int16_t>(wrap(clip(value) * 2));
    voice.next = low8((voice.next + 1U) % kKept);
  }
}

int SDsp::interpolate(const Voice& voice) const {
  const std::size_t part = voice.place >> 4 & 0xFF;
  const std::size_t from = voice.next + (static_cast<std::size_t>(voice.place) >> 12);
  const auto old = [&](std::size_t after) { return int{voice.samples[(from + after) % kKept]}; };
  int sum = kSDspBell[255 - part] * old(0) >> 11;
  sum += kSDspBell[511 - part] * old(1) >> 11;
  sum += kSDspBell[256 + part] * old(2) >> 11;
  sum = wrap(sum);
  sum += kSDspBell[part] * old(3) >> 11;
  return clip(sum) & ~1;
}

bool SDsp::due(unsigned rate) const {
  if (rate == 0) {
    return false;
  }
  const unsigned offset = rate < 30 ? kRateOffsets[rate % 3] : 0;
  return (counter_ + offset) % kRates[rate] == 0;
}

void SDsp::run_envelope(Voice& voice) {
  int envelope = voice.envelope;
  if (voice.phase == Envelope::Release) {
    voice.envelope = std::max(envelope - 8, 0);
    return;
  }
  const auto fall = [&envelope] {
    --envelope;
    envelope -= envelope >> 8;
  };
  unsigned rate = 0;
  unsigned setting = voice.adsr1;
  if ((now_adsr0_ & 0x80) != 0) {
    if (voice.phase == Envelope::Attack) {
      rate = (now_adsr0_ & 15U) * 2 + 1;
      envelope += rate < kAlways ? 0x20 : 0x400;
    } else {
      fall();
      rate = voice.phase == Envelope::Decay ? (now_adsr0_ >> 4 & 7U) * 2 + 16 : setting & 0x1F;
    }
  } else {
    setting = voice.gain;
    const unsigned mode = setting >> 5;
    rate = setting & 0x1F;
    if (mode < 4) { // the level itself
      envelope = static_cast<int>(setting << 4);
      rate = kAlways;
    } else if (mode == 4) {
      envelope -= 0x20;
    } else if (mode == 5) {
      fall();
    } else {
      constexpr int kSlowFrom = 0x600;
      const bool slow = mode == 7 && (voice.unclipped >= kSlowFrom || voice.unclipped < 0);
      envelope += slow ? 8 : 0x20;
    }
  }
  if (voice.phase == Envelope::Decay && envelope >> 8 == static_cast<int>(setting >> 5)) {
    voice.phase = Envelope::Sustain;
  }
  voice.unclipped = envelope;
  if (envelope < 0 || envelope > kEnvelopeTop) {
    envelope = envelope < 0 ? 0 : kEnvelopeTop;
    if (voice.phase == Envelope::Attack) {
      voice.phase = Envelope::Decay;
    }
  }
  if (due(rate)) {
    voice.envelope = envelope;
  }
}

void SDsp::mix(const Voice& voice, std::size_t number, std::size_t side) {
  const int amount = output_ * voice.volume[side] >> 7;
  mixed_[side] = clip(mixed_[side] + amount);
  if (has(now_echoing_, number)) {
    echo_out_[side] = clip(echo_out_[side] + amount);
  }
}

// ---- the echo, and what all voices share ----
void SDsp::run_common(int step) {
  switch (step) {
  case 22:
    begin_echo();
    break;
  case 23:
    add_taps(1, 2);
    read_echo(1);
    break;
  case 24:
    add_taps(3, 5);
    break;
  case 25:
    end_echo_filter();
    break;
  case 26:
    sample_[0] = output(0);
    feed_echo();
    break;
  case 27:
    now_modulated_ = modulated_;
    sample_[1] = output(1);
    mixed_ = {};
    if (muted_) {
      sample_ = {};
    }
    break;
  case 28:
    now_noisy_ = noisy_;
    now_echoing_ = echoing_;
    now_directory_ = directory_;
    now_echo_fixed_ = echo_fixed_;
    break;
  case 29:
    second_ = !second_;
    if (second_) {
      key_latch_ = low8(key_latch_ & ~static_cast<unsigned>(keyed_on_));
    }
    move_echo();
    break;
  case 30:
    write_echo(1);
    break;
  default:
    break;
  }
}

void SDsp::take_keys() {
  if (second_) {
    keyed_on_ = key_latch_;
    keyed_off_ = key_off_;
  }
  counter_ = low16((counter_ == 0 ? kCounterPeriod : counter_) - 1U);
  if (due(noise_rate_)) {
    const unsigned bit = (noise_ ^ noise_ >> 1) & 1U;
    noise_ = low16(bit << 14 | noise_ >> 1);
  }
}

int SDsp::echo_tap(std::size_t side, std::size_t tap) const {
  return history_[side][(history_at_ + tap + 1) % kTaps] * taps_[tap] >> 6;
}

void SDsp::read_echo(std::size_t side) {
  const unsigned at = echo_address_ + static_cast<unsigned>(side) * 2;
  const int value = wrap(static_cast<int>(static_cast<unsigned>(peek(at + 1)) << 8 | peek(at)));
  history_[side][history_at_] = static_cast<std::int16_t>(value >> 1);
}

void SDsp::write_echo(std::size_t side) {
  if (!now_echo_fixed_) {
    const unsigned at = echo_address_ + static_cast<unsigned>(side) * 2;
    const auto value = static_cast<unsigned>(echo_out_[side]);
    memory_[low16(at)] = low8(value);
    memory_[low16(at + 1)] = low8(value >> 8);
  }
  echo_out_[side] = 0;
}

void SDsp::begin_echo() {
  history_at_ = low8((history_at_ + 1U) % kTaps);
  echo_address_ = low16((static_cast<unsigned>(now_echo_page_) << 8) + echo_at_);
  read_echo(0);
  echo_in_ = {};
  add_taps(0, 0);
}

void SDsp::add_taps(std::size_t first, std::size_t last) {
  for (std::size_t side = 0; side < 2; ++side) {
    for (std::size_t tap = first; tap <= last; ++tap) {
      echo_in_[side] += echo_tap(side, tap);
    }
  }
}

// Only the last of the eight is held in the limits; the others run over.
void SDsp::end_echo_filter() {
  add_taps(6, 6);
  for (std::size_t side = 0; side < 2; ++side) {
    echo_in_[side] = clip(wrap(echo_in_[side]) + wrap(echo_tap(side, 7))) & ~1;
  }
}

void SDsp::feed_echo() {
  for (std::size_t side = 0; side < 2; ++side) {
    echo_out_[side] = clip(echo_out_[side] + wrap(echo_in_[side] * feedback_ >> 7)) & ~1;
  }
}

void SDsp::move_echo() {
  now_echo_page_ = echo_page_;
  if (echo_at_ == 0) {
    echo_length_ = low16(static_cast<unsigned>(delay_) << 11);
  }
  echo_at_ = low16(echo_at_ + 4U);
  if (echo_at_ >= echo_length_) {
    echo_at_ = 0;
  }
  write_echo(0);
  now_echo_fixed_ = echo_fixed_;
}

int SDsp::output(std::size_t side) const {
  return clip(wrap(mixed_[side] * volume_[side] >> 7) + wrap(echo_in_[side] * echo_volume_[side] >> 7));
}

void SDsp::sync_state(emu::StateArchive& archive) {
  archive.section("s_dsp", 1, [&] {
    archive.sync_array("registers", std::span(registers_));
    for (Voice& voice : voices_) {
      archive.sync_array("volume", std::span(voice.volume));
      archive.sync("pitch", voice.pitch);
      archive.sync("source", voice.source);
      archive.sync("adsr0", voice.adsr0);
      archive.sync("adsr1", voice.adsr1);
      archive.sync("gain", voice.gain);
      archive.sync("level", voice.level);
      archive.sync_array("samples", std::span(voice.samples));
      archive.sync("next", voice.next);
      archive.sync("place", voice.place);
      archive.sync("block", voice.block);
      archive.sync("in_block", voice.in_block);
      archive.sync("starting", voice.starting);
      archive.sync("phase", voice.phase);
      archive.sync("envelope", voice.envelope);
      archive.sync("unclipped", voice.unclipped);
      archive.sync("looped", voice.looped);
      voice.next %= kKept;
    }
    archive.sync("step", step_);
    step_ %= kSteps;
    archive.sync_array("sample", std::span(sample_));
    archive.sync("key_off", key_off_);
    archive.sync("modulated", modulated_);
    archive.sync("noisy", noisy_);
    archive.sync("echoing", echoing_);
    archive.sync("key_latch", key_latch_);
    archive.sync("keyed_on", keyed_on_);
    archive.sync("keyed_off", keyed_off_);
    archive.sync("now_modulated", now_modulated_);
    archive.sync("now_noisy", now_noisy_);
    archive.sync("now_echoing", now_echoing_);
    archive.sync("ended", ended_);
    archive.sync("silent", silent_);
    archive.sync("muted", muted_);
    archive.sync_array("main_volume", std::span(volume_));
    archive.sync_array("mixed", std::span(mixed_));
    archive.sync("counter", counter_);
    archive.sync("second", second_);
    archive.sync("noise_rate", noise_rate_);
    archive.sync("noise", noise_);
    archive.sync("directory", directory_);
    archive.sync("now_directory", now_directory_);
    archive.sync("now_source", now_source_);
    archive.sync("entry", entry_);
    archive.sync("next_block", next_block_);
    archive.sync("header", header_);
    archive.sync("packed", packed_);
    archive.sync("now_adsr0", now_adsr0_);
    archive.sync("level", level_);
    archive.sync("top", top_);
    archive.sync("pitch", pitch_);
    archive.sync("output", output_);
    archive.sync("feedback", feedback_);
    archive.sync_array("echo_volume", std::span(echo_volume_));
    archive.sync_array("taps", std::span(taps_));
    for (auto& side : history_) {
      archive.sync_array("history", std::span(side));
    }
    archive.sync("history_at", history_at_);
    archive.sync("echo_page", echo_page_);
    archive.sync("now_echo_page", now_echo_page_);
    archive.sync("delay", delay_);
    archive.sync("echo_fixed", echo_fixed_);
    archive.sync("now_echo_fixed", now_echo_fixed_);
    archive.sync_array("echo_in", std::span(echo_in_));
    archive.sync_array("echo_out", std::span(echo_out_));
    archive.sync("echo_address", echo_address_);
    archive.sync("echo_at", echo_at_);
    archive.sync("echo_length", echo_length_);
  });
}

} // namespace vitrine::devices

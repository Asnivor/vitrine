// SPDX-License-Identifier: GPL-3.0-only AND GPL-3.0-or-later
// Copyright (C) 2023-2025 kasami and the contributors of LoopyMSE and Gloopy
// Derived from: Gloopy @ a87f853d21 src/sound/loopysound.{h,cpp} and sound.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "devices/sound/upd937/upd937.h"

#include <algorithm>
#include <utility>

namespace vitrine::devices {

namespace {

// Where the ROM's tables are that its first words don't tell
constexpr int kRates = 0x1000;
constexpr int kVolumes = 0x1400;
constexpr int kPitches = 0x1600;
constexpr int kInstruments = 0x2200;
constexpr int kKeyMaps = 0x3DA0;
// And those that they do
enum Table : std::uint8_t { kParts, kPitchCurves, kVolumeCurves, kSamples };

constexpr int kMostVolume = 0xFFFF;
constexpr int kReleased = 16;
constexpr int kWholeSample = 0x8000;

} // namespace

void Upd937::reset(std::int64_t time) {
  next_ = time;
  next_part_ = 0;
  voices_.fill({});
  channels_.fill({});
  volume_clock_ = 0;
  pitch_clock_ = 0;
  sliders_.fill(4);
  panel_ = 0;
  panel_new_ = false;
  keys_ = 0;
  on_ = demo_ = false;
  arrangement_ = 0;
  status_ = running_status_ = values_ = 0;
  filter_ = {};
  mixed_.fill(0);
  out_.fill(0);
  share_out(false, false);
}

// ---- the samples ----

void Upd937::make_sample() {
  constexpr std::uint32_t kVolumeClocks = 96;
  // The pitches move 122 times a second.
  constexpr int kPitchStep = 15625;
  constexpr int kPitchClocks = 128 * kRate;
  if (panel_new_ && next_ >= panel_at_) {
    panel_new_ = false;
    press_panel(panel_);
  }
  next_part_ += clock_ % kRate;
  next_ += clock_ / kRate + (next_part_ >= kRate ? 1 : 0);
  next_part_ %= kRate;

  if (volume_clock_ == 0) {
    move_volumes();
  }
  volume_clock_ = (volume_clock_ + 1) % kVolumeClocks;
  pitch_clock_ += kPitchStep;
  if (pitch_clock_ >= kPitchClocks) {
    pitch_clock_ -= kPitchClocks;
    move_pitches();
  }
  for (Voice& voice : voices_) {
    play(voice);
  }
  mix();
}

void Upd937::play(Voice& voice) {
  constexpr int kMostStep = 0x1FF;
  if (++voice.volume_count >= voice.volume_period) {
    voice.volume_count = 0;
    const int step = std::min(voice.volume_step, kMostStep);
    const int volume = voice.falls ? std::max(voice.volume_target, voice.volume - step)
                                   : std::min(voice.volume_target, voice.volume + step);
    voice.volume = std::clamp(volume, 0, kMostVolume);
  }
  if (voice.volume == 0) {
    return;
  }
  const int pitch = voice.pitch + voice.pitch_offset / 16 + channels_[voice.channel].bend;
  voice.part += word(kPitches + pitch * 2);
  if (voice.part >= kWholeSample) {
    // Some of the ROM's samples run over. No sound jumps that far.
    constexpr int kMiddle = 0x800, kLow = -0x760, kHigh = 0x7FE;
    voice.part -= kWholeSample;
    voice.last = voice.current;
    int value = (word(voice.place * 2) >> 4) - kMiddle;
    if (voice.last < kLow && value > kHigh) {
      value = -kMiddle;
    } else if (voice.last > kHigh && value < kLow) {
      value = kMiddle - 1;
    }
    voice.current = value;
    ++voice.place;
  }
  if (voice.place > voice.end) {
    voice.place = voice.loop;
  }
}

// Every other voice goes to the right. Behind it all is a filter of two poles at 8.2 kHz.
void Upd937::mix() {
  static constexpr std::array<int, 5> kSliders = {0, 2048, 2580, 3251, 4096};
  constexpr int kMost = 32767;
  constexpr int kFine = 256;
  // tan(pi 8247 / 84864), Q 1.67, in parts of 100000h
  constexpr std::int64_t kIn = 80855, kFirst = 1466474, kSecond = -741318;
  constexpr int kShift = 20;
  constexpr int kGain = 1079; // 6.8 * 0.62, in parts of 256
  for (std::size_t side = 0; side < 2; ++side) {
    int sum = 0;
    for (std::size_t index = side; index < kVoices; index += 2) {
      const Voice& voice = voices_[index];
      if (voice.volume == 0) {
        continue;
      }
      int value = voice.last + (voice.current - voice.last) * voice.part / kWholeSample;
      value = static_cast<int>(std::int64_t{value} * voice.volume / (kMostVolume + 1));
      if (voice.channel > 0) {
        value = value * kSliders[sliders_[voice.channel == 3 ? 1 : 0]] / kSliders.back();
      }
      sum += value;
    }
    mixed_[side] = std::clamp(sum, -kMost, kMost);

    auto& [in_1, in_2, out_1, out_2] = filter_[side];
    const std::int64_t in = std::int64_t{mixed_[side]} * kFine;
    const std::int64_t value = (kIn * (in + 2 * in_1 + in_2) + kFirst * out_1 + kSecond * out_2) >> kShift;
    in_2 = std::exchange(in_1, in);
    out_2 = std::exchange(out_1, value);
    out_[side] = static_cast<std::int32_t>(
        std::clamp<std::int64_t>(value * kGain / (std::int64_t{kFine} * kFine), -kMost, kMost));
  }
}

// ---- the curves ----

void Upd937::set_ramp(Voice& voice, int rate) const {
  constexpr int kAtOnce = 127;
  if (rate == kAtOnce) {
    voice.volume_step = kMostVolume;
    voice.volume_period = 1;
  } else {
    const int place = kRates + (rate * 2 + 2) * 4;
    voice.volume_step = word(place);
    voice.volume_period = byte(place + 2) + 1;
  }
}

void Upd937::next_volume(Voice& voice) {
  bool again = true;
  bool went_back = false;
  while (again) {
    again = false;
    const int place = table(kVolumeCurves) + voice.volume_curve * 64 + voice.volume_place * 2;
    const int rate = byte(place) & 0x7F;
    const int target = word(kVolumes + byte(place + 1) * 2);
    voice.falls = byte(place) >= 0x80;
    if (rate == 0 && voice.falls) { // stays
      voice.volume_step = 0;
      voice.volume_period = 1;
    } else if (rate != 0x7F && target == 0 && !voice.falls && !went_back) { // from the start again
      voice.volume_place &= kReleased;
      went_back = again = true;
    } else {
      set_ramp(voice, rate);
    }
    voice.volume_target = target;
  }
}

void Upd937::move_volumes() {
  constexpr int kPhases = 4;
  for (Voice& voice : voices_) {
    if (++voice.volume_phase < kPhases) {
      continue;
    }
    voice.volume_phase = 0;
    bool changed = false;
    if (voice.volume_delay > 0) {
      if (--voice.volume_delay > 0) {
        continue;
      }
      changed = voice.active;
    }
    const bool reached = voice.falls ? voice.volume <= voice.volume_target : voice.volume >= voice.volume_target;
    if (voice.volume_place < kReleased && voice.volume > 0 && !voice.active) {
      voice.volume_place |= kReleased;
      changed = true;
    } else if (reached && voice.volume_target > 0 && voice.volume_step != 0) {
      voice.volume_place = ((voice.volume_place + 1) & 15) | (voice.volume_place & kReleased);
      changed = true;
    }
    if (changed) {
      next_volume(voice);
    }
  }
}

void Upd937::next_pitch(Voice& voice) {
  constexpr int kSteps = 8;
  bool again = true;
  bool went_back = false;
  while (again && voice.pitch_place < kSteps) {
    again = false;
    const int place = table(kPitchCurves) + voice.pitch_curve * 32 + voice.pitch_place * 4;
    const int rate = word(place);
    if ((rate & 0x2000) != 0) {
      voice.pitch_place = rate & 7;
      again = !std::exchange(went_back, true);
    } else {
      const int sign = (rate & 0x1000) != 0 ? -1 : 1;
      voice.pitch_step = (rate & 0xFFF) * sign;
      voice.pitch_target += word(place + 2) * 16 * sign;
    }
  }
}

void Upd937::move_pitches() {
  constexpr int kSteps = 8;
  for (Voice& voice : voices_) {
    if (voice.volume == 0) {
      continue;
    }
    bool changed = false;
    if (voice.pitch_delay > 0) {
      if (--voice.pitch_delay > 0) {
        continue;
      }
      changed = true;
    }
    if (voice.pitch_step != 0) {
      voice.pitch_offset += voice.pitch_step;
      if (voice.pitch_step > 0 ? voice.pitch_offset >= voice.pitch_target : voice.pitch_offset <= voice.pitch_target) {
        voice.pitch_offset = voice.pitch_target;
        voice.pitch_place = voice.pitch_place + 1 >= kSteps ? 1 : voice.pitch_place + 1;
        changed = true;
      }
    }
    if (changed) {
      next_pitch(voice);
    }
  }
}

// ---- the panel ----

void Upd937::share_out(bool several, bool all) {
  static constexpr std::array<std::uint8_t, kChannels + 1> kFirst = {0, 12, 20, 24, 32};
  constexpr std::uint8_t kAlone = 24;
  for (Voice& voice : voices_) {
    voice.channel = 0;
  }
  for (std::size_t index = 0; index < kChannels; ++index) {
    Channel& channel = channels_[index];
    channel.first = several ? kFirst[index] : std::uint8_t{0};
    channel.count = several ? static_cast<std::uint8_t>(kFirst[index + 1] - kFirst[index]) : index == 0 ? kAlone : 0;
    channel.hears = index == 0 || (several && (index < 3 || all));
    channel.next = 0;
    for (Voice& voice : voices_of(channel)) {
      voice.channel = static_cast<std::uint8_t>(index);
    }
  }
}

void Upd937::silence(bool first_program) {
  constexpr int kNoProgram = 128;
  for (Channel& channel : channels_) {
    choose(channel, first_program ? 0 : kNoProgram);
  }
}

void Upd937::set_panel(std::uint16_t keys, std::int64_t time) {
  constexpr std::uint16_t kKeys = 0xFFF;
  if (const std::uint16_t now = keys & kKeys; now != panel_) {
    panel_ = now;
    panel_new_ = true;
    panel_at_ = time + clock_ / 30;
  }
}

void Upd937::press_panel(std::uint16_t keys) {
  enum Key : std::uint8_t { kDemo = 1, kThree = 2, kFour = 4, kOn = 0x10, kMidi = 0x20 };
  for (std::size_t index = 0; index < sliders_.size(); ++index) {
    const int place = keys >> (6 + index * 3) & 7;
    if (place != 0) {
      sliders_[index] = (place & 1) != 0 ? 2 : (place & 2) != 0 ? 3 : 4;
    }
  }
  const auto now = static_cast<std::uint8_t>(keys & 0x3F);
  const int pressed = now & ~std::exchange(keys_, now);
  on_ = on_ || (pressed & kOn) != 0;
  if (!on_) {
    return;
  }
  if ((pressed & kOn) != 0) {
    arrangement_ = 0;
    share_out(false, false);
    silence(true);
  }
  if ((pressed & kDemo) != 0) {
    demo_ = !demo_;
    if (demo_) {
      silence(false);
    }
  }
  if ((pressed & kMidi) != 0 && arrangement_ == 0) {
    arrangement_ = 1;
    share_out(false, false);
    silence(true);
  }
  if ((pressed & kFour) != 0 && (arrangement_ == 1 || arrangement_ == 3)) {
    arrangement_ = 4;
    share_out(true, true);
    silence(false);
  }
  if ((pressed & kThree) != 0 && arrangement_ == 1) {
    arrangement_ = 3;
    share_out(true, false);
    silence(false);
  }
}

// ---- MIDI ----

void Upd937::receive(std::uint8_t value) {
  constexpr std::uint8_t kSystem = 0xF0, kAnyTime = 0xF8;
  if (!on_ || demo_ || arrangement_ == 0) {
    return;
  }
  if (value >= 0x80) {
    if (value < kAnyTime) {
      status_ = value;
      running_status_ = value < kSystem ? value : std::uint8_t{0};
      values_ = 0;
    }
    return;
  }
  if (status_ == 0 || status_ >= kSystem) {
    return;
  }
  value_[values_++] = value;
  const int kind = status_ >> 4;
  if (values_ == (kind == 0xC || kind == 0xD ? 1 : 2)) {
    take_message();
    values_ = 0;
    status_ = running_status_;
  }
}

void Upd937::take_message() {
  constexpr std::uint8_t kSustain = 0x40;
  const std::size_t index = status_ & 15;
  if (index >= kChannels || !channels_[index].hears) {
    return;
  }
  Channel& channel = channels_[index];
  switch (status_ >> 4) {
  case 0x8:
    key_up(channel, value_[0]);
    break;
  case 0x9:
    if (value_[1] > 0) {
      key_down(channel, value_[0]);
    } else {
      key_up(channel, value_[0]);
    }
    break;
  case 0xB:
    if (value_[0] == kSustain) {
      sustain(channel, value_[1] >= 0x40);
    }
    break;
  case 0xC:
    choose(channel, value_[0]);
    break;
  case 0xE:
    channel.bend = byte(kRates + (value_[1] << 1 | value_[1] >> 6) * 4 + 3) - 0x80;
    break;
  default:
    break;
  }
}

Upd937::Voice& Upd937::free_voice(Channel& channel) {
  const std::span<Voice> voices = voices_of(channel);
  std::size_t found = channel.next;
  for (std::size_t tried = 0; tried < voices.size() && voices[found].active; ++tried) {
    found = (found + 1) % voices.size();
  }
  channel.next = static_cast<std::uint8_t>((found + 1) % voices.size());
  return voices[found];
}

// A note takes two voices, one for each side, or four.
void Upd937::key_down(Channel& channel, int note) {
  constexpr int kLowest = 36, kHighest = 96, kOctave = 12, kNoPitch = 0x200;
  int key = note;
  while (key < kLowest) {
    key += kOctave;
  }
  while (key > kHighest) {
    key -= kOctave;
  }
  const int instrument = kInstruments + channel.program * 4;
  const int voices = (byte(instrument + 3) & 0x10) != 0 ? 4 : 2;
  const int from = key - kLowest;
  const int zone = byte(kKeyMaps + byte(instrument + 2) * 32 + from / 2) >> ((from & 1) * 4) & 15;
  int part = table(kParts) + (word(instrument) + zone * voices * 3) * 2;
  for (int count = 0; count < voices; ++count, part += 6) {
    Voice& voice = free_voice(channel);
    const std::uint8_t owner = voice.channel;
    voice = {};
    voice.channel = owner;
    voice.note = static_cast<std::uint8_t>(note);
    voice.active = true;
    voice.pitch_curve = word(part);
    voice.volume_curve = word(part + 2);

    const int sample = table(kSamples) + word(part + 4) * 10;
    voice.place = long_word(sample + 1);
    voice.end = long_word(sample + 4);
    voice.loop = long_word(sample + 7);
    voice.pitch = byte(sample) > 0 ? (key - byte(sample)) * 32 : kNoPitch;

    const int volumes = table(kVolumeCurves) + voice.volume_curve * 64;
    if (byte(volumes + 1) == 0) { // it begins later
      voice.volume_delay = (byte(volumes) + 1) * 2;
      voice.volume_place = 1;
    } else {
      voice.falls = byte(volumes) >= 0x80;
      voice.volume_target = word(kVolumes + byte(volumes + 1) * 2);
      set_ramp(voice, byte(volumes) & 0x7F);
    }
    const int pitches = table(kPitchCurves) + voice.pitch_curve * 32;
    const int first = word(pitches);
    voice.pitch_offset = voice.pitch_target = (first & 0xFFF) * (first >= 0x1000 ? -16 : 16);
    voice.pitch_delay = word(pitches + 2) + 1;
    voice.pitch_place = 1;
  }
}

void Upd937::key_up(Channel& channel, int note) {
  const std::span<Voice> voices = voices_of(channel);
  const std::size_t each = (byte(kInstruments + channel.program * 4 + 3) & 0x10) != 0 ? 4 : 2;
  for (std::size_t first = 0; first + each <= voices.size(); first += each) {
    if (voices[first].note != note || !voices[first].active || voices[first].sustained) {
      continue;
    }
    for (Voice& voice : voices.subspan(first, each)) {
      voice.sustained = voice.sustained || channel.sustains;
      voice.active = channel.sustains;
    }
    break;
  }
}

void Upd937::sustain(Channel& channel, bool on) {
  channel.sustains = on;
  if (!on) {
    for (Voice& voice : voices_of(channel)) {
      voice.active = voice.active && !voice.sustained;
      voice.sustained = false;
    }
  }
}

void Upd937::choose(Channel& channel, int program) {
  constexpr int kPrograms = 110;
  constexpr int kFade = 512; // samples
  for (Voice& voice : voices_of(channel)) {
    voice.active = voice.sustained = false;
    voice.volume_step = (voice.volume + kFade - 1) / kFade;
    voice.volume_period = 1;
    voice.volume_target = 0;
    voice.falls = true;
    voice.volume_place = kReleased;
  }
  channel.next = 0;
  if (program < kPrograms) {
    channel.program = static_cast<std::uint8_t>(program);
  }
}

// ---- the state ----

void Upd937::sync_state(emu::StateArchive& archive) {
  archive.section("upd937", 1, [&] {
    archive.sync("next", next_);
    archive.sync("next_part", next_part_);
    archive.sync("volume_clock", volume_clock_);
    archive.sync("pitch_clock", pitch_clock_);
    archive.sync_array("sliders", std::span(sliders_));
    archive.sync("panel", panel_);
    archive.sync("panel_at", panel_at_);
    archive.sync("panel_new", panel_new_);
    archive.sync("keys", keys_);
    archive.sync("on", on_);
    archive.sync("demo", demo_);
    archive.sync("arrangement", arrangement_);
    archive.sync("status", status_);
    archive.sync("running_status", running_status_);
    archive.sync("values", values_);
    archive.sync_array("value", std::span(value_));
    archive.sync_array("mixed", std::span(mixed_));
    archive.sync_array("out", std::span(out_));
    for (auto& side : filter_) {
      archive.sync_array("filter", std::span(side));
    }
    for (Channel& channel : channels_) {
      archive.sync("hears", channel.hears);
      archive.sync("sustains", channel.sustains);
      archive.sync("first", channel.first);
      archive.sync("count", channel.count);
      archive.sync("next_voice", channel.next);
      archive.sync("program", channel.program);
      archive.sync("bend", channel.bend);
    }
    for (Voice& voice : voices_) {
      archive.sync("channel", voice.channel);
      archive.sync("note", voice.note);
      archive.sync("active", voice.active);
      archive.sync("sustained", voice.sustained);
      archive.sync("pitch", voice.pitch);
      archive.sync("volume", voice.volume);
      archive.sync("volume_target", voice.volume_target);
      archive.sync("volume_step", voice.volume_step);
      archive.sync("volume_period", voice.volume_period);
      archive.sync("volume_count", voice.volume_count);
      archive.sync("falls", voice.falls);
      archive.sync("volume_curve", voice.volume_curve);
      archive.sync("volume_place", voice.volume_place);
      archive.sync("volume_delay", voice.volume_delay);
      archive.sync("volume_phase", voice.volume_phase);
      archive.sync("pitch_curve", voice.pitch_curve);
      archive.sync("pitch_place", voice.pitch_place);
      archive.sync("pitch_delay", voice.pitch_delay);
      archive.sync("pitch_offset", voice.pitch_offset);
      archive.sync("pitch_step", voice.pitch_step);
      archive.sync("pitch_target", voice.pitch_target);
      archive.sync("end", voice.end);
      archive.sync("loop", voice.loop);
      archive.sync("place", voice.place);
      archive.sync("part", voice.part);
      archive.sync("last", voice.last);
      archive.sync("current", voice.current);
    }
  });
  if (archive.is_reading()) {
    values_ &= 1;
    sliders_[0] = std::min<std::uint8_t>(sliders_[0], 4);
    sliders_[1] = std::min<std::uint8_t>(sliders_[1], 4);
    for (Voice& voice : voices_) {
      voice.channel &= kChannels - 1;
    }
    for (Channel& channel : channels_) {
      channel.first = std::min<std::uint8_t>(channel.first, kVoices);
      channel.count = std::min<std::uint8_t>(channel.count, static_cast<std::uint8_t>(kVoices - channel.first));
      channel.next = channel.count == 0 ? std::uint8_t{0} : static_cast<std::uint8_t>(channel.next % channel.count);
    }
  }
}

} // namespace vitrine::devices

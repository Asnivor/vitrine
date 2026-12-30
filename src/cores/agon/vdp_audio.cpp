// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023-2025 the Agon VDP's authors, for the channels and envelopes (MIT, licenses/MIT-agon-vdp.txt)
// Copyright (c) 2019-2022 Fabrizio Di Vittorio, for the waveforms
//
// Derived from: agon-vdp v2.16.0 video/agon_audio.h, video/audio_channel.h, video/audio_sample.h,
//               video/enhanced_samples_generator.h, video/envelopes/; vdp-gl (the Agon's fork of FabGL 1.0.8)
//               src/devdrivers/soundgen.{h,cpp}

#include "cores/agon/vdp_audio.h"

#include <algorithm>
#include <bit>
#include <utility>

namespace vitrine::agon {

namespace {

constexpr std::array<std::int8_t, 65> kQuarterSine{
    0,   3,   6,   9,   12,  16,  19,  22,  25,  28,  31,  34,  37,  40,  43,  46,  49,  51,  54,  57,  60,  63,
    65,  68,  71,  73,  76,  78,  81,  83,  85,  88,  90,  92,  94,  96,  98,  100, 102, 104, 106, 107, 109, 111,
    112, 113, 115, 116, 117, 118, 120, 121, 122, 122, 123, 124, 125, 125, 126, 126, 126, 127, 127, 127, 127};

int sine(std::uint32_t index) { // 256 to the circle
  const std::uint32_t half = index & 0x7F;
  const int value = kQuarterSine[half <= 64 ? half : 128 - half];
  return (index & 0x80) != 0 ? -value : value;
}

// The line between two values
int between(std::int64_t at, std::int64_t length, int from, int to) {
  return length == 0 ? to : static_cast<int>(at * (to - from) / length) + from;
}

int of_level(int volume, int level) { return volume * level / 127; }

std::uint32_t total(const std::vector<AudioProcessor::Phase>& phases) {
  std::uint32_t sum = 0;
  for (const auto& phase : phases) {
    sum += phase.duration;
  }
  return sum;
}

int phased_volume(const AudioProcessor::VolumeEnvelope& envelope, int volume, std::uint32_t elapsed,
                  std::uint32_t duration) {
  const auto& [attack, sustain, release] = envelope.phases;
  std::uint32_t at = elapsed;
  int start = 0;
  const std::uint32_t attack_length = total(attack);
  if (at < attack_length) {
    for (const auto& phase : attack) {
      if (at < phase.duration) {
        return between(at, phase.duration, start, of_level(volume, phase.level));
      }
      at -= phase.duration;
      start = of_level(volume, phase.level);
    }
  } else {
    start = of_level(volume, attack.empty() ? 127 : attack.back().level);
  }
  at -= attack_length;
  std::uint32_t position = attack_length;
  const int sustain_volume = of_level(volume, sustain.empty() ? 127 : sustain.back().level);
  if (const std::uint32_t sustain_length = total(sustain); sustain_length > 0) { // over and over
    while (position < duration) {
      if (at > sustain_length) {
        const std::uint32_t laps =
            std::min((at - 1) / sustain_length, (duration - position + sustain_length - 1) / sustain_length);
        at -= laps * sustain_length;
        position += laps * sustain_length;
        start = sustain_volume;
        continue;
      }
      for (const auto& phase : sustain) {
        if (at < phase.duration) {
          return between(at, phase.duration, start, of_level(volume, phase.level));
        }
        at -= phase.duration;
        position += phase.duration;
        start = of_level(volume, phase.level);
      }
    }
  } else if (elapsed < duration) { // spread over the time that there is
    const std::uint32_t length = duration - attack_length;
    if (sustain.size() <= 1) {
      return between(at, length, start, sustain_volume);
    }
    const std::uint32_t each = length / static_cast<std::uint32_t>(sustain.size());
    for (const auto& phase : sustain) {
      if (at < each) {
        return between(at, each, start, of_level(volume, phase.level));
      }
      at -= each;
      start = of_level(volume, phase.level);
    }
    return start;
  } else {
    at = elapsed - duration;
    start = sustain_volume;
  }
  for (const auto& phase : release) {
    if (at < phase.duration) {
      return between(at, phase.duration, start, of_level(volume, phase.level));
    }
    at -= phase.duration;
    start = of_level(volume, phase.level);
  }
  return 0;
}

int simple_volume(const AudioProcessor::VolumeEnvelope& envelope, int volume, std::uint32_t elapsed,
                  std::int32_t duration) {
  std::uint32_t at = elapsed;
  if (at < envelope.attack) {
    return static_cast<int>(at * static_cast<std::uint32_t>(volume) / envelope.attack);
  }
  at -= envelope.attack;
  const int sustain = of_level(volume, envelope.sustain);
  if (at < envelope.decay) {
    return between(at, envelope.decay, volume, sustain);
  }
  at -= envelope.decay;
  const auto held =
      duration < 0 ? elapsed : static_cast<std::uint32_t>(std::max(duration - (envelope.attack + envelope.decay), 0));
  if (at < held) {
    return sustain;
  }
  at -= held;
  return at < envelope.release ? between(at, envelope.release, sustain, 0) : 0;
}

} // namespace

std::uint32_t AudioProcessor::Sample::size() const {
  std::uint32_t bytes = 0;
  for (const BlockPtr& block : blocks) {
    bytes += static_cast<std::uint32_t>(block->bytes.size());
  }
  return bytes;
}

void AudioProcessor::reset() {
  *this = {};
  for (int i = 0; i < 3; ++i) {
    enable(i);
  }
}

void AudioProcessor::run(std::uint32_t cycles, std::vector<Step>& steps) {
  constexpr std::uint32_t kPerMillisecond = kClock / 1000;
  until_millisecond_ += cycles;
  while (until_millisecond_ >= kPerMillisecond) {
    until_millisecond_ -= kPerMillisecond;
    ++milliseconds_;
    for (Channel& c : channels_) {
      if (c.present) {
        millisecond(c);
      }
    }
  }
  const std::uint64_t end = std::uint64_t{until_sample_} + std::uint64_t{cycles} * rate_;
  std::uint64_t at = kClock;
  for (; at <= end; at += kClock) {
    if (const int level = next_level(); level != level_) {
      level_ = level;
      steps.push_back({static_cast<std::uint32_t>((at - until_sample_) / rate_), level});
    }
  }
  until_sample_ = static_cast<std::uint32_t>(end - (at - kClock));
}

int AudioProcessor::next_level() {
  int sum = 0;
  int volumes = 0;
  for (Channel& c : channels_) {
    if (c.present && c.sounding) {
      sum += generate(c);
      volumes += c.level;
    }
  }
  const int share = volumes != 0 ? std::min(127, 127 * 127 / volumes) : 127;
  return sum * share / 127 * volume_ / 127;
}

int AudioProcessor::generate(Channel& c) {
  switch (c.wave) {
  case Noise:
    c.noise = static_cast<std::uint16_t>((c.noise >> 1) ^ ((c.noise & 1) != 0 ? 0xB400 : 0));
    return (127 - (c.noise >> 8)) * c.level / 127;
  case VicNoise: {
    const int turns = std::max(static_cast<int>(4'433'618 / 8 / c.rate), 1);
    int sum = 0;
    for (int i = 0; i < turns; ++i) {
      if (c.counter >= 127) {
        c.counter = c.pitch;
        if ((c.shift & 1) != 0) {
          c.bits = static_cast<std::uint8_t>((c.bits << 1) | (~(c.bits >> 7) & 1));
        }
        c.shift = static_cast<std::uint16_t>(c.shift << 1);
        const int bit = (c.shift >> 3) ^ (c.shift >> 12) ^ (c.shift >> 14) ^ (c.shift >> 15);
        c.shift = static_cast<std::uint16_t>(c.shift | (bit & 1));
      } else {
        ++c.counter;
      }
      sum += (c.bits & 1) != 0 ? 127 : -128;
    }
    return sum / turns * c.level / 127;
  }
  case SampleWave: {
    while (c.fraction >= 1.0) {
      c.previous = c.current;
      c.current = next_sample(c);
      c.fraction -= 1.0;
    }
    const int value = static_cast<int>(c.current * c.fraction + c.previous * (1.0 - c.fraction));
    c.fraction += c.per_output;
    return value * c.level / 127;
  }
  default:
    break;
  }
  if (c.pitch == 0) { // back to the middle
    if (c.last == 0) {
      c.phase = 0;
    }
    c.last += c.last < 0 ? 1 : c.last > 0 ? -1 : 0;
    return c.last;
  }
  const std::uint32_t index = c.phase >> 11;
  int value = 0;
  switch (c.wave) {
  case Square:
    value = index <= c.duty ? 127 : -127;
    break;
  case Triangle:
    value = ((index & 0x80) != 0 ? -1 : 1) * (static_cast<int>(index & 0x3F) * 2 - ((index & 0x40) != 0 ? 0 : 127));
    break;
  case Sawtooth:
    value = static_cast<int>(index) - 128;
    break;
  default:
    value = sine(index);
    break;
  }
  c.last = value * c.level / 127;
  c.phase = (c.phase + c.step) & 0x7FFFF;
  return c.last;
}

double AudioProcessor::sample_step(const Channel& c, int frequency) {
  const double tuned = c.sample->frequency > 0 ? static_cast<double>(frequency) / c.sample->frequency : 1.0;
  return tuned * (static_cast<double>(c.sample->rate) / static_cast<double>(c.rate));
}

void AudioProcessor::tune(Channel& c, int frequency) {
  switch (c.wave) {
  case Noise:
    return;
  case VicNoise:
    if (c.pitch != frequency) {
      c.pitch = frequency >= 127 ? 0 : frequency;
      c.shift = 0x0202;
      c.counter = 0;
      c.bits = 0;
    }
    return;
  case SampleWave:
    c.pitch = frequency;
    c.per_output = sample_step(c, frequency);
    return;
  default:
    if (c.pitch != frequency) {
      c.pitch = frequency;
      c.step = (static_cast<std::uint32_t>(frequency) * 256U << 11) / c.rate;
    }
    return;
  }
}

int AudioProcessor::next_sample(Channel& c) {
  const Sample& sample = *c.sample;
  int value = 0;
  if (c.block < sample.blocks.size()) {
    const auto& bytes = sample.blocks[c.block]->bytes;
    if (c.index < bytes.size()) {
      value = sample.is_unsigned ? bytes[c.index] - 128 : static_cast<std::int8_t>(bytes[c.index]);
    }
    if (++c.index >= bytes.size()) {
      c.index = 0;
      ++c.block;
    }
  }
  if (--c.repeat == 0) {
    rewind(c, static_cast<std::uint32_t>(sample.repeat_start));
  }
  return value;
}

void AudioProcessor::rewind(Channel& c, std::uint32_t position) {
  const Sample& sample = *c.sample;
  c.repeat =
      sample.repeat_length < 0 ? static_cast<std::int32_t>(sample.size() - position)
      : sample.repeat_length > 0
          ? static_cast<std::int32_t>(static_cast<std::uint32_t>(sample.repeat_start + sample.repeat_length) - position)
          : 0;
  c.block = 0;
  c.index = position;
  while (c.block < sample.blocks.size() && c.index >= sample.blocks[c.block]->bytes.size()) {
    c.index -= static_cast<std::uint32_t>(sample.blocks[c.block]->bytes.size());
    ++c.block;
  }
  c.fraction = 0.0;
  // The first two, which don't count towards the repeat
  const std::int32_t repeat = std::exchange(c.repeat, 0);
  c.previous = next_sample(c);
  c.current = next_sample(c);
  c.repeat = repeat;
}

int AudioProcessor::volume_at(const Channel& c, std::uint32_t elapsed) {
  switch (c.volume_envelope.kind) {
  case VolumeEnvelope::Kind::Simple:
    return simple_volume(c.volume_envelope, c.volume, elapsed, c.duration);
  case VolumeEnvelope::Kind::Phases:
    return phased_volume(c.volume_envelope, c.volume, elapsed, static_cast<std::uint32_t>(c.duration));
  default:
    return c.volume;
  }
}

int AudioProcessor::frequency_at(const Channel& c, std::uint32_t elapsed) {
  const FrequencyEnvelope& envelope = c.frequency_envelope;
  if (!envelope.on) {
    return c.frequency;
  }
  std::uint32_t steps = 0;
  int whole = 0;
  for (const Phase& phase : envelope.phases) {
    steps += phase.duration;
    whole += phase.duration * phase.level;
  }
  if (steps == 0 || envelope.step_length == 0) { // which would stop the real one with an error
    return c.frequency;
  }
  std::uint32_t step = elapsed / envelope.step_length % steps;
  const std::uint32_t loops = elapsed / (steps * envelope.step_length);
  if ((envelope.control & FrequencyEnvelope::kRepeats) == 0 && loops > 0) {
    return (c.frequency + whole) & 0xFFFF;
  }
  std::int64_t frequency = c.frequency;
  if ((envelope.control & FrequencyEnvelope::kCumulative) != 0) {
    frequency += std::int64_t{loops} * whole;
  }
  for (const Phase& phase : envelope.phases) {
    if (step < phase.duration) {
      frequency += std::int64_t{step} * phase.level;
      break;
    }
    frequency += std::int64_t{phase.duration} * phase.level;
    step -= phase.duration;
  }
  if ((envelope.control & FrequencyEnvelope::kRestrict) != 0 && (frequency < 0 || frequency > 65535)) {
    return 0;
  }
  return static_cast<int>(frequency & 0xFFFF);
}

bool AudioProcessor::releasing(const Channel& c, std::uint32_t elapsed) {
  if (c.duration < 0) {
    return false;
  }
  std::uint32_t least = 0;
  switch (c.volume_envelope.kind) {
  case VolumeEnvelope::Kind::Simple:
    least = c.volume_envelope.attack + c.volume_envelope.decay;
    break;
  case VolumeEnvelope::Kind::Phases:
    least = total(c.volume_envelope.phases[0]);
    break;
  default:
    break;
  }
  return elapsed >= std::max(static_cast<std::uint32_t>(c.duration), least);
}

bool AudioProcessor::finished(const Channel& c, std::uint32_t elapsed) {
  if (c.duration < 0) {
    return false;
  }
  const auto duration = static_cast<std::uint32_t>(c.duration);
  const VolumeEnvelope& envelope = c.volume_envelope;
  switch (envelope.kind) {
  case VolumeEnvelope::Kind::Simple:
    return elapsed >= std::max(duration, std::uint32_t{envelope.attack} + envelope.decay) + envelope.release;
  case VolumeEnvelope::Kind::Phases: {
    const std::uint32_t sustain = total(envelope.phases[1]);
    std::uint32_t least = total(envelope.phases[0]) + sustain;
    if (sustain != 0 && least < duration) { // whole turns of it
      least += (duration - least) / sustain * sustain;
    }
    return elapsed >= std::max(duration, least) + total(envelope.phases[2]);
  }
  default:
    return elapsed >= duration;
  }
}

void AudioProcessor::go_idle(Channel& c) {
  c.sounding = false;
  c.state = State::Idle;
}

void AudioProcessor::millisecond(Channel& c) {
  const std::uint32_t elapsed = milliseconds_ - c.started;
  switch (c.state) {
  case State::Idle:
    return;
  case State::Pending:
    c.started = milliseconds_;
    c.level = static_cast<std::int8_t>(volume_at(c, 0));
    if (c.wave == SampleWave) {
      rewind(c, 0);
    }
    tune(c, frequency_at(c, 0));
    c.sounding = true;
    c.state = c.volume_envelope.kind != VolumeEnvelope::Kind::None || c.frequency_envelope.on ? State::PlayLoop
                                                                                              : State::Playing;
    return;
  case State::Playing:
    if (c.duration >= 0 && elapsed >= static_cast<std::uint32_t>(c.duration)) {
      go_idle(c);
    }
    return;
  case State::PlayLoop:
  case State::Release:
    break;
  }
  const bool in_release = c.state == State::Release;
  if (!in_release && releasing(c, elapsed)) {
    c.state = State::Release;
  }
  if (c.volume_envelope.kind != VolumeEnvelope::Kind::None) {
    c.level = static_cast<std::int8_t>(volume_at(c, elapsed));
  }
  if (c.frequency_envelope.on) {
    tune(c, frequency_at(c, elapsed));
  }
  if (in_release && finished(c, elapsed)) {
    go_idle(c);
  }
}

int AudioProcessor::play(int number, int volume, int frequency, int duration) {
  Channel* c = channel(number);
  if (c == nullptr) {
    return 1;
  }
  if (c->wave == SampleWave && c->volume == 0 && c->state != State::Idle) {
    go_idle(*c);
  }
  if (c->state != State::Idle && c->state != State::Release) {
    return 0;
  }
  c->volume = static_cast<std::uint8_t>(volume);
  c->frequency = static_cast<std::uint16_t>(frequency);
  c->duration = duration == 65535 ? -1 : duration;
  if (c->duration == 0 && c->wave == SampleWave) { // as long as it is
    const double step = sample_step(*c, frequency);
    const double length = static_cast<double>(std::uint32_t{c->sample->size() * 1000U} / c->rate);
    c->duration = step > 0 ? static_cast<std::int32_t>(std::min(length / step, 2.0e9)) : 1;
    if (c->volume_envelope.kind == VolumeEnvelope::Kind::Simple) {
      c->duration -= c->volume_envelope.release;
    } else if (c->volume_envelope.kind == VolumeEnvelope::Kind::Phases) {
      c->duration -= static_cast<std::int32_t>(total(c->volume_envelope.phases[2]));
    }
    c->duration = c->duration < 0 ? 1 : c->duration;
  }
  c->state = State::Pending;
  return 1;
}

int AudioProcessor::status(int number) const {
  const Channel* c = channel(number);
  if (c == nullptr) {
    return 255;
  }
  int status = 0;
  if (c->sounding) {
    status |= c->duration == -1 ? 0x05 : 0x01;
  }
  if (c->state == State::Pending || c->state == State::Playing || c->state == State::PlayLoop) {
    status |= 0x02;
  }
  return status | (c->volume_envelope.kind != VolumeEnvelope::Kind::None ? 0x08 : 0) |
         (c->frequency_envelope.on ? 0x10 : 0);
}

int AudioProcessor::set_volume(int number, int volume) {
  if (number == 255) { // of everything
    if (volume != 255) {
      volume_ = static_cast<std::uint8_t>(std::min(volume, 127));
    }
    return volume_;
  }
  Channel* c = channel(number);
  if (c == nullptr) {
    return 255;
  }
  if (volume == 255) {
    return c->volume;
  }
  const auto value = static_cast<std::uint8_t>(std::min(volume, 127));
  const bool enveloped = c->volume_envelope.kind != VolumeEnvelope::Kind::None;
  switch (c->state) {
  case State::Idle:
    if (value > 0) {
      c->volume = value;
      c->duration = -1;
      c->state = State::Pending;
    }
    break;
  case State::PlayLoop:
    if (value == 0) {
      c->duration = static_cast<std::int32_t>(milliseconds_ - c->started);
      if (!enveloped) {
        c->volume = 0;
      }
    } else {
      c->volume = value;
    }
    break;
  case State::Pending:
    c->volume = value;
    break;
  case State::Release:
    c->volume = value;
    if (!enveloped) {
      c->level = static_cast<std::int8_t>(value);
    }
    break;
  case State::Playing:
    c->volume = value;
    c->level = static_cast<std::int8_t>(value);
    if (value == 0 && c->wave != SampleWave) {
      go_idle(*c);
    }
    break;
  }
  return c->volume;
}

int AudioProcessor::set_frequency(int number, int frequency) {
  Channel* c = channel(number);
  if (c == nullptr) {
    return 0;
  }
  c->frequency = static_cast<std::uint16_t>(frequency);
  if (c->state != State::Pending) {
    tune(*c, c->frequency);
  }
  return 1;
}

int AudioProcessor::set_waveform(int number, int wave, std::uint16_t sample_id) {
  Channel* c = channel(number);
  if (c == nullptr) {
    return 0;
  }
  if (wave >= 128) { // the samples of the older commands, -1 and below
    sample_id = static_cast<std::uint16_t>(kFirstSample + (255 - wave));
    wave = SampleWave;
  }
  SamplePtr sample;
  if (wave == SampleWave) {
    const auto found = samples_.find(sample_id);
    if (found == samples_.end()) {
      return 0;
    }
    sample = found->second;
  } else if (wave > VicNoise) {
    return 0;
  }
  const Channel old = *c;
  *c = {};
  c->present = true;
  c->volume = old.volume;
  c->frequency = old.frequency;
  c->duration = old.duration;
  c->started = old.started;
  c->volume_envelope = old.volume_envelope;
  c->frequency_envelope = old.frequency_envelope;
  c->wave = static_cast<std::uint8_t>(wave);
  c->rate = rate_;
  c->sample = std::move(sample);
  return 1;
}

int AudioProcessor::set_duration(int number, std::int32_t duration) {
  Channel* c = channel(number);
  if (c == nullptr) {
    return 0;
  }
  c->duration = duration == 0xFFFFFF ? -1 : duration;
  if (c->state == State::Idle) {
    c->state = State::Pending;
  } else if (c->state == State::Playing) {
    go_idle(*c);
  }
  return 1;
}

int AudioProcessor::set_rate(int number, int rate) {
  const auto value = static_cast<std::uint32_t>(rate == 65535 || rate == 0 ? kDefaultRate : rate);
  if (number == 255) {
    rate_ = value;
    until_sample_ = 0;
    for (Channel& c : channels_) {
      c.rate = value;
      if (c.wave == SampleWave && c.sample != nullptr) {
        c.per_output = sample_step(c, c.pitch);
      }
    }
    return 1;
  }
  Channel* c = channel(number);
  if (c == nullptr) {
    return 0;
  }
  c->rate = value;
  if (c->wave == SampleWave) {
    c->per_output = sample_step(*c, c->pitch);
  }
  return 1;
}

int AudioProcessor::set_parameter(int number, std::uint8_t parameter, int value) {
  Channel* c = channel(number);
  if (c == nullptr) {
    return 0;
  }
  switch (parameter & 0x0F) {
  case 0:
    if (c->wave != Square) {
      return 0;
    }
    c->duty = static_cast<std::uint8_t>(value);
    return 1;
  case 2:
    return set_volume(number, value & 0xFF);
  case 3:
    return set_frequency(number, (parameter & 0x80) != 0 ? value : (c->frequency & 0xFF00) | (value & 0xFF));
  default:
    return 0;
  }
}

int AudioProcessor::seek(int number, std::uint32_t position) {
  Channel* c = channel(number);
  if (c == nullptr || c->wave != SampleWave) {
    return 0;
  }
  rewind(*c, position);
  return 1;
}

int AudioProcessor::enable(int number) {
  if (number < 0 || number >= kChannels) {
    return 0;
  }
  Channel& c = channels_[static_cast<std::size_t>(number)];
  if (!c.present) {
    c = {};
    c.present = true;
    c.rate = rate_;
  }
  return 1;
}

int AudioProcessor::disable(int number) {
  Channel* c = channel(number);
  if (c == nullptr) {
    return 0;
  }
  go_idle(*c);
  return 1;
}

int AudioProcessor::set_envelope(int number, VolumeEnvelope envelope) {
  Channel* c = channel(number);
  if (c == nullptr) {
    return 0;
  }
  c->volume_envelope = std::move(envelope);
  return 1;
}

int AudioProcessor::set_envelope(int number, FrequencyEnvelope envelope) {
  Channel* c = channel(number);
  if (c == nullptr) {
    return 0;
  }
  c->frequency_envelope = std::move(envelope);
  return 1;
}

int AudioProcessor::make_sample(std::uint16_t id, const Buffer& blocks, std::uint8_t format, std::uint32_t rate,
                                int frequency) {
  auto sample = std::make_shared<Sample>();
  sample->blocks = blocks;
  sample->is_unsigned = (format & 7) == 1;
  sample->rate = rate;
  sample->frequency = static_cast<std::uint16_t>(frequency);
  samples_[id] = std::move(sample);
  return 1;
}

int AudioProcessor::clear_sample(std::uint16_t id) { return samples_.erase(id) != 0 ? 0 : 1; }

int AudioProcessor::set_sample_frequency(std::uint16_t id, std::uint16_t frequency) {
  const auto found = samples_.find(id);
  if (found == samples_.end()) {
    return 0;
  }
  found->second->frequency = frequency;
  return 1;
}

int AudioProcessor::set_sample_repeat_start(std::uint16_t id, std::uint32_t start) {
  const auto found = samples_.find(id);
  if (found == samples_.end()) {
    return 0;
  }
  found->second->repeat_start = static_cast<std::int32_t>(start);
  return 1;
}

int AudioProcessor::set_sample_repeat_length(std::uint16_t id, std::uint32_t length) {
  const auto found = samples_.find(id);
  if (found == samples_.end()) {
    return 0;
  }
  found->second->repeat_length = length == 0xFFFFFF ? -1 : static_cast<std::int32_t>(length);
  return 1;
}

namespace {

void sync_phases(emu::StateArchive& ar, std::vector<AudioProcessor::Phase>& phases) {
  auto count = static_cast<std::uint8_t>(phases.size());
  ar.sync("phases", count);
  if (ar.is_reading()) {
    phases.assign(count, {});
  }
  for (auto& phase : phases) {
    ar.sync("level", phase.level);
    ar.sync("duration", phase.duration);
  }
}

void sync_double(emu::StateArchive& ar, std::string_view name, double& value) {
  auto bits = std::bit_cast<std::uint64_t>(value);
  ar.sync(name, bits);
  value = std::bit_cast<double>(bits);
}

} // namespace

void AudioProcessor::sync_state(emu::StateArchive& ar, SharedState& shared) {
  std::vector<SamplePtr> seen;
  const auto sync_sample = [&](SamplePtr& sample) {
    std::uint32_t number = 0;
    if (sample != nullptr) {
      number = static_cast<std::uint32_t>(std::ranges::find(seen, sample) - seen.begin()) + 1;
    }
    ar.sync("sample", number);
    if (number == 0) {
      sample.reset();
      return;
    }
    if (number <= seen.size()) {
      sample = seen[number - 1];
      return;
    }
    if (ar.is_reading()) {
      sample = std::make_shared<Sample>();
    }
    seen.push_back(sample);
    auto blocks = static_cast<std::uint32_t>(sample->blocks.size());
    ar.sync("blocks", blocks);
    if (ar.is_reading()) {
      sample->blocks.assign(std::min<std::uint32_t>(blocks, 1U << 20), {});
    }
    for (BlockPtr& block : sample->blocks) {
      shared.block(ar, block);
    }
    ar.sync("is_unsigned", sample->is_unsigned);
    ar.sync("rate", sample->rate);
    ar.sync("frequency", sample->frequency);
    ar.sync("repeat_start", sample->repeat_start);
    ar.sync("repeat_length", sample->repeat_length);
  };

  auto count = static_cast<std::uint32_t>(samples_.size());
  ar.sync("samples", count);
  if (ar.is_reading()) {
    samples_.clear();
    for (std::uint32_t i = 0; i < count; ++i) {
      std::uint16_t id = 0;
      ar.sync("id", id);
      sync_sample(samples_[id]);
    }
  } else {
    for (auto& [id, sample] : samples_) {
      std::uint16_t key = id;
      ar.sync("id", key);
      sync_sample(sample);
    }
  }
  for (Channel& c : channels_) {
    ar.sync("present", c.present);
    if (!c.present) {
      continue;
    }
    ar.sync("state", c.state);
    ar.sync("wave", c.wave);
    ar.sync("volume", c.volume);
    ar.sync("frequency", c.frequency);
    ar.sync("duration", c.duration);
    ar.sync("started", c.started);
    ar.sync("envelope", c.volume_envelope.kind);
    ar.sync("attack", c.volume_envelope.attack);
    ar.sync("decay", c.volume_envelope.decay);
    ar.sync("sustain", c.volume_envelope.sustain);
    ar.sync("release", c.volume_envelope.release);
    for (auto& phases : c.volume_envelope.phases) {
      sync_phases(ar, phases);
    }
    ar.sync("frequency_envelope", c.frequency_envelope.on);
    ar.sync("step_length", c.frequency_envelope.step_length);
    ar.sync("control", c.frequency_envelope.control);
    sync_phases(ar, c.frequency_envelope.phases);
    ar.sync("sounding", c.sounding);
    ar.sync("level", c.level);
    ar.sync("pitch", c.pitch);
    ar.sync("channel_rate", c.rate);
    ar.sync("phase", c.phase);
    ar.sync("step", c.step);
    ar.sync("last", c.last);
    ar.sync("duty", c.duty);
    ar.sync("noise", c.noise);
    ar.sync("shift", c.shift);
    ar.sync("counter", c.counter);
    ar.sync("bits", c.bits);
    sync_sample(c.sample);
    ar.sync("index", c.index);
    ar.sync("block", c.block);
    ar.sync("repeat", c.repeat);
    ar.sync("previous", c.previous);
    ar.sync("current", c.current);
    sync_double(ar, "per_output", c.per_output);
    sync_double(ar, "fraction", c.fraction);
    if (c.wave == SampleWave && c.sample == nullptr) { // nothing that we write
      c.wave = Square;
    }
    c.rate = std::max(c.rate, 1U);
  }
  ar.sync("master_volume", volume_);
  ar.sync("rate", rate_);
  rate_ = std::max(rate_, 1U);
  ar.sync("until_sample", until_sample_);
  ar.sync("until_millisecond", until_millisecond_);
  ar.sync("milliseconds", milliseconds_);
  ar.sync("level", level_);
}

} // namespace vitrine::agon

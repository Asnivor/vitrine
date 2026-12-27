// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023-2025 the Agon VDP's authors, for the behaviour (MIT, licenses/MIT-agon-vdp.txt)
//
// Derived from: agon-vdp v2.16.0 video/vdu_audio.h

#include "cores/agon/vdp.h"

#include <utility>

namespace vitrine::agon {

void Vdp::audio_command() {
  enum Command : std::uint8_t {
    Play,
    Status,
    Volume,
    Frequency,
    Waveform,
    Sample,
    VolumeEnvelope,
    FrequencyEnvelope,
    Enable,
    Disable,
    Reset,
    Seek,
    Duration,
    Rate,
    Parameter,
  };
  const int channel = read();
  const int what = read();
  int status = -1; // no answer
  switch (what) {
  case Play: {
    const int volume = read();
    const int frequency = read16();
    if (const int duration = read16(); duration >= 0) {
      status = audio.play(channel, volume, frequency, duration == 0xFFFF ? -1 : duration);
    }
    break;
  }
  case Status:
    status = audio.status(channel);
    break;
  case Volume:
    if (const int volume = read(); volume >= 0) {
      status = audio.set_volume(channel, volume);
    }
    break;
  case Frequency:
    if (const int frequency = read16(); frequency >= 0) {
      status = audio.set_frequency(channel, frequency);
    }
    break;
  case Waveform: {
    const int wave = read();
    const int sample = wave == AudioProcessor::SampleWave ? read16() : 0;
    if (wave >= 0 && sample >= 0) {
      status = audio.set_waveform(channel, static_cast<std::int8_t>(wave), static_cast<std::uint16_t>(sample));
    }
    break;
  }
  case Sample:
    status = sample_command(channel);
    break;
  case VolumeEnvelope:
  case FrequencyEnvelope:
    if (const int type = read(); type >= 0) {
      status = !audio.enabled(channel)  ? 0
               : what == VolumeEnvelope ? volume_envelope(channel, type)
                                        : frequency_envelope(channel, type);
    }
    break;
  case Enable:
    status = audio.enable(channel);
    break;
  case Disable:
    status = audio.disable(channel);
    break;
  case Reset:
    status = 0;
    if (audio.enabled(channel)) {
      audio.disable(channel);
      status = audio.enable(channel);
    }
    break;
  case Seek:
    if (const int position = read24(); position >= 0) {
      status = audio.seek(channel, static_cast<std::uint32_t>(position));
    }
    break;
  case Duration:
    if (const int duration = read24(); duration >= 0) {
      status = audio.set_duration(channel, duration == 0xFFFFFF ? -1 : duration);
    }
    break;
  case Rate:
    if (const int rate = read16(); rate >= 0) {
      status = audio.set_rate(channel, rate);
    }
    break;
  case Parameter: {
    const int parameter = read();
    if (const int value = (parameter & 0x80) != 0 ? read16() : read(); parameter >= 0 && value >= 0) {
      status = audio.set_parameter(channel, static_cast<std::uint8_t>(parameter), value);
    }
    break;
  }
  default:
    break;
  }
  if (status >= 0 && !starved_) {
    run_callbacks(CallbackSending | PacketAudio);
    send(PacketAudio, {channel, status});
  }
}

// The channel is the sample's number here, counted down from -1.
int Vdp::sample_command(int channel) {
  enum Command : std::uint8_t {
    Load,
    Clear,
    FromBuffer,
    SetFrequency,
    BufferSetFrequency,
    SetRepeatStart,
    BufferSetRepeatStart,
    SetRepeatLength,
    BufferSetRepeatLength,
    Describe = 0x10,
  };
  constexpr int kTuneable = 0x10;
  constexpr int kWithRate = 0x08;
  constexpr int kUsualFrequency = 523;
  const int what = read();
  if (what < 0) {
    return -1;
  }
  int id = static_cast<std::uint16_t>(AudioProcessor::kFirstSample - static_cast<std::int8_t>(channel) - 1);
  if (what == FromBuffer || what == BufferSetFrequency || what == BufferSetRepeatStart ||
      what == BufferSetRepeatLength || what == Describe) {
    id = read16();
    if (id < 0) {
      return -1;
    }
  }
  const auto number = static_cast<std::uint16_t>(id);
  switch (what) {
  case Load: {
    const int length = read24();
    if (length < 0) {
      return -1;
    }
    if (static_cast<std::size_t>(length) > kMemory) {
      return 0;
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
    if (!read_bytes(bytes.data(), bytes.size())) {
      return 0;
    }
    clear_buffer(number);
    BlockPtr block = new_block(bytes.size());
    if (block == nullptr) {
      return 0;
    }
    block->bytes = std::move(bytes);
    buffers_[number].push_back(std::move(block));
    return audio.make_sample(number, buffers_[number], 0, AudioProcessor::kDefaultRate, 0);
  }
  case Clear:
    return audio.clear_sample(number);
  case FromBuffer: {
    const int format = read();
    if (format < 0) {
      return -1;
    }
    const int rate = (format & kWithRate) != 0 ? read16() : AudioProcessor::kDefaultRate;
    if (rate < 0) {
      return -1;
    }
    const Buffer* const blocks = buffer(number);
    if (blocks == nullptr) {
      return 0;
    }
    return audio.make_sample(number, *blocks, static_cast<std::uint8_t>(format & 7), static_cast<std::uint32_t>(rate),
                             (format & kTuneable) != 0 ? kUsualFrequency : 0);
  }
  case SetFrequency:
  case BufferSetFrequency: {
    const int frequency = read16();
    return frequency < 0 ? -1 : audio.set_sample_frequency(number, static_cast<std::uint16_t>(frequency));
  }
  case SetRepeatStart:
  case BufferSetRepeatStart: {
    const int start = read24();
    return start < 0 ? -1 : audio.set_sample_repeat_start(number, static_cast<std::uint32_t>(start));
  }
  case SetRepeatLength:
  case BufferSetRepeatLength: {
    const int length = read24();
    return length < 0 ? -1
                      : audio.set_sample_repeat_length(number, length == 0xFFFFFF ? 0xFFFFFFFF
                                                                                  : static_cast<std::uint32_t>(length));
  }
  case Describe:
    return -1;
  default:
    return 0;
  }
}

int Vdp::volume_envelope(int channel, int type) {
  using Envelope = AudioProcessor::VolumeEnvelope;
  Envelope envelope;
  switch (type) {
  case 0:
    return audio.set_envelope(channel, envelope);
  case 1: {
    const int attack = read16();
    const int decay = read16();
    const int sustain = read();
    const int release = read16();
    if (release < 0) {
      return 0;
    }
    envelope.kind = Envelope::Kind::Simple;
    envelope.attack = static_cast<std::uint16_t>(attack);
    envelope.decay = static_cast<std::uint16_t>(decay);
    envelope.sustain = static_cast<std::uint8_t>(sustain);
    envelope.release = static_cast<std::uint16_t>(release);
    return audio.set_envelope(channel, std::move(envelope));
  }
  case 2:
    envelope.kind = Envelope::Kind::Phases;
    for (auto& phases : envelope.phases) {
      const int count = read();
      for (int i = 0; i < count; ++i) {
        const int level = read();
        const int duration = read16();
        if (duration < 0) {
          return 0;
        }
        phases.push_back({level, static_cast<std::uint16_t>(duration)});
      }
      if (count < 0) {
        return 0;
      }
    }
    return audio.set_envelope(channel, std::move(envelope));
  default:
    return 0;
  }
}

int Vdp::frequency_envelope(int channel, int type) {
  AudioProcessor::FrequencyEnvelope envelope;
  if (type == 0) {
    return audio.set_envelope(channel, envelope);
  }
  if (type != 1) {
    return 0;
  }
  const int count = read();
  const int control = read();
  const int step = read16();
  if (step < 0) {
    return 0;
  }
  envelope.on = true;
  envelope.control = static_cast<std::uint8_t>(control);
  envelope.step_length = static_cast<std::uint16_t>(step);
  for (int i = 0; i < count; ++i) {
    const int adjustment = read16();
    const int steps = read16();
    if (steps < 0) {
      return 0;
    }
    envelope.phases.push_back({static_cast<std::int16_t>(adjustment), static_cast<std::uint16_t>(steps)});
  }
  return audio.set_envelope(channel, std::move(envelope));
}

} // namespace vitrine::agon

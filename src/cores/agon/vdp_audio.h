// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023-2025 the Agon VDP's authors, for the channels and envelopes (MIT, licenses/MIT-agon-vdp.txt)
// Copyright (c) 2019-2022 Fabrizio Di Vittorio, for the waveforms
//
// Derived from: agon-vdp v2.16.0 video/agon_audio.h, video/audio_channel.h, video/audio_sample.h,
//               video/enhanced_samples_generator.h, video/envelopes/; vdp-gl (the Agon's fork of FabGL 1.0.8)
//               src/devdrivers/soundgen.{h,cpp}

#pragma once

#include "cores/agon/vdp_context.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::agon {

// The sound that the video processor makes: up to 32 channels with envelopes, by its program's own arithmetic, which
// ends in an 8-bit converter 16,384 times a second.
class AudioProcessor {
public:
  static constexpr std::uint32_t kClock = 18'432'000;
  static constexpr std::uint16_t kDefaultRate = 16384;
  static constexpr int kChannels = 32;
  static constexpr std::uint16_t kFirstSample = 0xFB00; // the buffer of the sample with number -1

  enum Wave : std::uint8_t { Square, Triangle, Sawtooth, Sine, Noise, VicNoise, SampleWave = 8 };

  struct Step {           // of the converter's output
    std::uint32_t at = 0; // cycles from the start of the run
    int level = 0;        // -127 to 127
  };

  struct Phase {
    int level = 0;
    std::uint16_t duration = 0;
  };
  struct VolumeEnvelope {
    enum class Kind : std::uint8_t { None, Simple, Phases } kind = Kind::None;
    std::uint16_t attack = 0;
    std::uint16_t decay = 0;
    std::uint8_t sustain = 0;
    std::uint16_t release = 0;
    std::array<std::vector<Phase>, 3> phases; // attack, sustain and release
  };
  struct FrequencyEnvelope {
    bool on = false;
    std::uint16_t step_length = 0; // milliseconds
    std::uint8_t control = 0;
    std::vector<Phase> phases; // what each of its steps adds, and how many steps

    static constexpr std::uint8_t kRepeats = 1;
    static constexpr std::uint8_t kCumulative = 2;
    static constexpr std::uint8_t kRestrict = 4;
  };

  void reset();
  void run(std::uint32_t cycles, std::vector<Step>& steps);

  // Each gives the byte that goes back to the program.
  int play(int channel, int volume, int frequency, int duration);
  [[nodiscard]] bool enabled(int number) const { return channel(number) != nullptr; }
  [[nodiscard]] int status(int channel) const;
  int set_volume(int channel, int volume);
  int set_frequency(int channel, int frequency);
  int set_waveform(int channel, int wave, std::uint16_t sample);
  int set_duration(int channel, std::int32_t duration);
  int set_rate(int channel, int rate);
  int set_parameter(int channel, std::uint8_t parameter, int value);
  int seek(int channel, std::uint32_t position);
  int enable(int channel);
  int disable(int channel);
  int set_envelope(int channel, VolumeEnvelope envelope);
  int set_envelope(int channel, FrequencyEnvelope envelope);

  int make_sample(std::uint16_t id, const Buffer& blocks, std::uint8_t format, std::uint32_t rate, int frequency);
  int clear_sample(std::uint16_t id);
  void clear_samples() { samples_.clear(); }
  int set_sample_frequency(std::uint16_t id, std::uint16_t frequency);
  int set_sample_repeat_start(std::uint16_t id, std::uint32_t start);
  int set_sample_repeat_length(std::uint16_t id, std::uint32_t length);

  void sync_state(emu::StateArchive& ar, SharedState& shared);

private:
  struct Sample {
    Buffer blocks;
    bool is_unsigned = false;
    std::uint32_t rate = kDefaultRate;
    std::uint16_t frequency = 0; // that it plays at its own rate at, or 0 when it can't be tuned
    std::int32_t repeat_start = 0;
    std::int32_t repeat_length = -1; // all of it

    [[nodiscard]] std::uint32_t size() const;
  };
  using SamplePtr = std::shared_ptr<Sample>;

  enum class State : std::uint8_t { Idle, Pending, Playing, PlayLoop, Release };

  struct Channel {
    bool present = false;
    State state = State::Idle;
    std::uint8_t wave = Square;
    std::uint8_t volume = 64;
    std::uint16_t frequency = 750;
    std::int32_t duration = -1; // milliseconds, -1 for ever
    std::uint32_t started = 0;
    VolumeEnvelope volume_envelope;
    FrequencyEnvelope frequency_envelope;

    // The generator
    bool sounding = false;
    std::int8_t level = 100;
    int pitch = 0;
    std::uint32_t rate = kDefaultRate;
    std::uint32_t phase = 0;
    std::uint32_t step = 0;
    int last = 0;
    std::uint8_t duty = 127;
    std::uint16_t noise = 0xFAB7;
    std::uint16_t shift = 0x0202;
    int counter = 0;
    std::uint8_t bits = 0;
    SamplePtr sample;
    std::uint32_t index = 0;
    std::uint32_t block = 0;
    std::int32_t repeat = 0;
    int previous = 0;
    int current = 0;
    double per_output = 1.0; // samples for each of the converter's
    double fraction = 0.0;
  };

  [[nodiscard]] Channel* channel(int number) {
    return number >= 0 && number < kChannels && channels_[static_cast<std::size_t>(number)].present
               ? &channels_[static_cast<std::size_t>(number)]
               : nullptr;
  }
  [[nodiscard]] const Channel* channel(int number) const { return const_cast<AudioProcessor*>(this)->channel(number); }

  void millisecond(Channel& channel);
  [[nodiscard]] int next_level();
  static int generate(Channel& channel);
  static void go_idle(Channel& channel);
  static void tune(Channel& channel, int frequency);
  static void rewind(Channel& channel, std::uint32_t position);
  static int next_sample(Channel& channel);
  [[nodiscard]] static double sample_step(const Channel& channel, int frequency);
  [[nodiscard]] static int volume_at(const Channel& channel, std::uint32_t elapsed);
  [[nodiscard]] static int frequency_at(const Channel& channel, std::uint32_t elapsed);
  [[nodiscard]] static bool releasing(const Channel& channel, std::uint32_t elapsed);
  [[nodiscard]] static bool finished(const Channel& channel, std::uint32_t elapsed);

  std::array<Channel, kChannels> channels_;
  std::map<std::uint16_t, SamplePtr> samples_;
  std::uint8_t volume_ = 100;
  std::uint32_t rate_ = kDefaultRate;
  std::uint32_t until_sample_ = 0; // in 1/rate_ of a cycle
  std::uint32_t until_millisecond_ = 0;
  std::uint32_t milliseconds_ = 0;
  int level_ = 0;
};

} // namespace vitrine::agon

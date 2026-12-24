// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/lisa/sound.h"

namespace vitrine::cores::lisa {
namespace {

constexpr int kVolumeStep = 3400;  // the swing of the quietest; three resistors, each half the last, make the rest

} // namespace

Sound::Sound(int clock, bool halved) : halved_(halved) { synth_.set_rates(clock, emu::kAudioSampleRate); }

void Sound::set_tone(bool high, std::uint64_t time) {
  if (high == tone_) {
    return;
  }
  tone_ = high;
  if (!halved_) {
    output_ = !high;  // the line rests high
  } else if (high) {
    output_ = !output_;
  }
  set_level(time);
}

void Sound::set_volume(int volume, std::uint64_t time) {
  volume_ = static_cast<std::uint8_t>(volume);
  set_level(time);
}

void Sound::set_level(std::uint64_t time) {
  // A transistor pulls the volume's voltage to the ground for one half of the wave, so a silent speaker doesn't hear
  // the volume change.
  const int level = output_ ? volume_ * kVolumeStep : 0;
  if (level != level_) {
    const auto offset = static_cast<std::uint32_t>(time > start_ ? time - start_ : 0);
    synth_.add_delta(offset, level - level_, level - level_);
    level_ = level;
  }
}

emu::AudioView Sound::end_frame(std::uint64_t start, std::uint64_t end) {
  emu::AudioView view{};
  view.samples = synth_.end_frame(static_cast<std::uint32_t>(end - start));
  start_ = end;
  return view;
}

void Sound::sync_state(emu::StateArchive& archive) {
  archive.section("LisaSound", 1, [&] {
    synth_.sync_state(archive);
    archive.sync("Tone", tone_);
    archive.sync("Output", output_);
    archive.sync("Volume", volume_);
    archive.sync("Level", level_);
    archive.sync("Start", start_);
  });
}

} // namespace vitrine::cores::lisa

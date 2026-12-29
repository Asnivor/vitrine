// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (c) cam900
// Derived from: MAME @ db241df3f0 src/devices/sound/huc6230.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "devices/sound/huc6230/huc6230.h"

#include "devices/sound/synth/band_limited_synth.h"

#include <algorithm>
#include <cstddef>
#include <span>
#include <string>

namespace vitrine::devices {
namespace {

enum Register { kControl = 0x10, kVolumes = 0x11, kLineVolumes = 0x15 };
constexpr int kInterpolates = 0x04, kHeld = 0x10; // for the first voice; the second's are the next bits

// How loud the parts are against each other, as the chip's summing resistors have it: the PSG through R, a voice of
// ADPCM through 2R, the disc through 4R.
constexpr int kPsgGain = 384;
constexpr int kGainOf32 = 27;

constexpr std::array<std::int16_t, 49> kSteps{16,  17,  19,  21,  23,  25,   28,   31,   34,   37,  41,  45,  50,
                                              55,  60,  66,  73,  80,  88,   97,   107,  118,  130, 143, 157, 173,
                                              190, 209, 230, 253, 279, 307,  337,  371,  408,  449, 494, 544, 598,
                                              658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552};
constexpr std::array<std::int8_t, 8> kStepChanges{-1, -1, -1, -1, 2, 4, 6, 8};

// 1.5 dB less for each below 3Fh, in 32768ths; nothing from 1Bh down.
int volume_of(std::uint8_t setting) {
  constexpr int kLoudest = 0x3F, kSilent = 0x1B;
  constexpr std::array<int, 4> kQuarters{32768, 27554, 23170, 19484};
  if (setting <= kSilent) {
    return 0;
  }
  const int below = kLoudest - setting;
  return kQuarters[static_cast<std::size_t>(below & 3)] >> (below / 4);
}

// The clocks that the disc's volume takes to pass a level: it falls by an octave in the same time.
int glide_clocks(int level) {
  constexpr int kLast = 63'490; // the last bit, to silence or from it
  if (level < 16) {
    return kLast;
  }
  int clocks = 32;
  for (int octave = 512; level < octave; octave /= 2) {
    clocks *= 2;
  }
  return clocks;
}

} // namespace

HuC6230::HuC6230() { psg_.gain_ = kPsgGain; }

void HuC6230::reset(int time, StereoSynth& synth) {
  psg_.run_to(time, synth);
  psg_.write(1, 0, synth); // silent, so that what the synthesiser holds goes back to nothing
  psg_ = {};
  psg_.gain_ = kPsgGain;
  psg_.time_ = time;
  voices_.fill({});
  control_ = 0;
  glides_.fill({});
  line_.fill(0);
  output(time, synth);
}

void HuC6230::write(int address, std::uint8_t value, int time, StereoSynth& synth) {
  constexpr std::uint8_t kVolumeBits = 0x3F;
  if (address < kControl) {
    psg_.run_to(time, synth);
    psg_.write(address, value, synth);
  } else if (address == kControl) {
    for (std::size_t index = 0; index < voices_.size(); ++index) {
      const int held = kHeld << index;
      if ((control_ & held) == 0 && (value & held) != 0) {
        voices_[index].level = 0;
        voices_[index].step = 0;
      }
    }
    control_ = value;
    output(time, synth);
  } else if (address < kLineVolumes) {
    const auto index = static_cast<std::size_t>(address - kVolumes);
    voices_[index / 2].volume[index % 2] = value & kVolumeBits;
    output(time, synth);
  } else if (address < kRegisters) {
    glides_[static_cast<std::size_t>(address - kLineVolumes)].set(value & kVolumeBits);
  }
}

void HuC6230::step(const std::array<int, 2>& codes, int rate, int time, StereoSynth& synth) {
  constexpr int kLowest = -0x4000, kHighest = 0x3FFF;
  for (std::size_t index = 0; index < voices_.size(); ++index) {
    Voice& voice = voices_[index];
    const bool interpolates = (control_ & kInterpolates << index) != 0;
    if (const int code = codes[index]; code >= 0) {
      voice.change = 0;
      if ((control_ & kHeld << index) == 0) {
        const auto size = static_cast<std::size_t>(code & 7);
        const int change = kSteps[static_cast<std::size_t>(voice.step)] * ((code & 7) + 1);
        voice.change = interpolates ? change >> rate : change;
        if ((code & 8) != 0) {
          voice.change = -voice.change;
        }
        voice.step = std::clamp(voice.step + kStepChanges[size], 0, static_cast<int>(kSteps.size()) - 1);
      }
      voice.changes = interpolates ? 1 << rate : 1;
    }
    if (voice.changes != 0) {
      voice.level = std::clamp(voice.level + voice.change, kLowest, kHighest);
      --voice.changes;
    }
  }
  output(time, synth);
}

void HuC6230::line_in(int left, int right, int clocks, int time, StereoSynth& synth) {
  line_ = {left, right};
  for (Glide& glide : glides_) {
    glide.run(clocks);
  }
  output(time, synth);
}

// Up to 16 n + 15, or down to 16 n.
void HuC6230::Glide::set(int volume) {
  constexpr int kFull = 0x3F, kTop = 1023;
  const int up = volume == kFull ? kTop : volume != 0 ? volume * 16 + 15 : 0;
  const int down = volume == kFull ? kTop : volume * 16;
  const int wanted = up > level ? up : std::min(down, level);
  if (wanted != level && target == level) {
    wait = glide_clocks(wanted > level ? level + 1 : level);
  }
  target = wanted;
}

void HuC6230::Glide::run(int clocks) {
  constexpr int kLeast = 16; // below it there is only silence
  if (level == target) {
    return;
  }
  wait -= clocks;
  while (wait <= 0 && level != target) {
    if (target > level) {
      level = level < kLeast ? std::min(target, kLeast) : level + 1;
    } else {
      level = level < kLeast ? target : level - 1;
    }
    if (level != target) {
      wait += glide_clocks(target > level ? level + 1 : level);
    }
  }
}

void HuC6230::output(int time, StereoSynth& synth) {
  constexpr int kTop = 1023;
  std::array<int, 2> out{};
  for (std::size_t side = 0; side < out.size(); ++side) {
    int sum = line_[side] / 2 * glides_[side].level / kTop;
    for (const Voice& voice : voices_) {
      sum += voice.level * volume_of(voice.volume[side]) / 32768;
    }
    out[side] = sum * kGainOf32 / 32;
  }
  if (out != level_) {
    synth.add_delta(static_cast<std::uint32_t>(time), out[0] - level_[0], out[1] - level_[1]);
    level_ = out;
  }
}

void HuC6230::sync_state(emu::StateArchive& archive) {
  archive.section("huc6230", 1, [&] {
    archive.sync("selected", psg_.selected_);
    archive.sync("master", psg_.master_);
    archive.sync("lfo_rate", psg_.lfo_rate_);
    archive.sync("lfo_control", psg_.lfo_control_);
    archive.sync("time", psg_.time_);
    for (std::size_t index = 0; index < psg_.channels_.size(); ++index) {
      const std::string prefix = "wave" + std::to_string(index);
      HuC6280Psg::Channel& channel = psg_.channels_[index];
      archive.sync_array(prefix + "_wave", std::span(channel.wave));
      archive.sync(prefix + "_frequency", channel.frequency);
      archive.sync(prefix + "_position", channel.position);
      archive.sync(prefix + "_sample", channel.sample);
      archive.sync(prefix + "_control", channel.control);
      archive.sync(prefix + "_balance", channel.balance);
      archive.sync(prefix + "_noise", channel.noise);
      archive.sync(prefix + "_remaining", channel.remaining);
      archive.sync(prefix + "_shift", channel.shift);
      archive.sync(prefix + "_left", channel.left);
      archive.sync(prefix + "_right", channel.right);
      channel.position &= 31;
    }
    for (std::size_t index = 0; index < voices_.size(); ++index) {
      const std::string prefix = "voice" + std::to_string(index);
      Voice& voice = voices_[index];
      archive.sync(prefix + "_level", voice.level);
      archive.sync(prefix + "_step", voice.step);
      archive.sync(prefix + "_change", voice.change);
      archive.sync(prefix + "_changes", voice.changes);
      archive.sync_array(prefix + "_volume", std::span(voice.volume));
      voice.step = std::clamp(voice.step, 0, static_cast<int>(kSteps.size()) - 1);
    }
    archive.sync("control", control_);
    for (std::size_t index = 0; index < glides_.size(); ++index) {
      const std::string prefix = "glide" + std::to_string(index);
      archive.sync(prefix + "_level", glides_[index].level);
      archive.sync(prefix + "_target", glides_[index].target);
      archive.sync(prefix + "_wait", glides_[index].wait);
    }
    archive.sync_array("line", std::span(line_));
    archive.sync_array("level", std::span(level_));
  });
}

} // namespace vitrine::devices

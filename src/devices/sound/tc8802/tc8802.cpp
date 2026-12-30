// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) Jonathan Gevaryahu, Klaus Hotsummer
// Derived from: MAME @ 83f41d69 src/devices/sound/tc8802.cpp, tc8802.h (pull request 16403): the commands, the frames,
//   the tables and the synthesis

#include "devices/sound/tc8802/tc8802.h"

#include <algorithm>
#include <cstdlib>
#include <type_traits>

namespace vitrine::devices {
namespace {

constexpr int kSampleRate = 10'000;
constexpr int kSteps = 8;            // of the interpolation, over a frame
constexpr std::int32_t kOne = 16384; // of a coefficient
constexpr std::int32_t kLimit = 16383;
constexpr std::int32_t kSource = 4096;
constexpr std::int32_t kPulse = 6523;

// The condition's bits.
constexpr unsigned kExternal = 0x04;
constexpr unsigned kSourceB = 0x08; // voiced speech from a pulse, not a triangle
constexpr unsigned kEight = 0x10;   // coefficients
constexpr unsigned kShort = 0x40;   // frames of 10 ms, not 20
constexpr unsigned kFiftyBits = 0x80;

constexpr std::array<int, 10> kBits = {7, 5, 5, 4, 4, 4, 4, 3, 3, 3};
constexpr std::array<std::size_t, 10> kOffsets = {0, 128, 160, 192, 208, 224, 240, 256, 264, 272};

// 1.3 dB a step, as measured on a recording of a Socrates.
constexpr std::array<std::int16_t, 32> kEnergy = {
    0, 46, 53, 62, 72, 84, 97, 113, 131, 152, 177, 205,
    238, 277, 322, 374, 434, 504, 585, 680, 790, 917, 1065, 1237,
    1437, 1669, 1938, 2251, 2614, 3036, 3527, 4096};
constexpr std::int32_t kFullEnergy = 4096;

// The coefficients, k1 to k10 one after the other: estimates fitted to that recording, for nobody has read the chip's.
constexpr std::array<std::int16_t, 280> kCoefficients = {
    2971, 2708, 2384, 2060, 1736, 1136, 464, 128, 128, 96, 32, -448,
    -747, -1045, -1344, -1643, -1941, -2240, -2456, -2511, -2566, -2621, -3530, -4106,
    -4260, -4331, -4589, -5185, -5615, -5650, -5805, -6226, -7209, -7537, -7864, -8192,
    -8192, -8289, -8500, -8847, -9216, -9592, -10039, -10486, -10486, -10525, -10564, -10628,
    -10855, -11082, -11310, -11484, -11578, -11673, -11758, -11777, -11796, -12386, -12679, -12748,
    -12817, -13105, -13435, -13521, -13607, -13693, -13780, -13857, -13902, -13946, -13991, -14036,
    -14196, -14425, -14654, -14731, -14772, -14814, -14855, -14896, -14931, -14967, -15002, -15038,
    -15073, -15073, -15401, -15401, -15401, -15458, -15515, -15583, -15656, -15729, -15729, -15729,
    -15729, -15729, -15733, -15745, -16032, -16032, -16056, -16060, -16064, -16064, -16064, -16072,
    -16088, -16128, -16192, -16224, -16225, -16230, -16236, -16241, -16247, -16253, -16259, -16265,
    -16271, -16276, -16282, -16288, -16294, -16300, -16302, -16302, 15104, 14600, 14097, 13626,
    13530, 13435, 11141, 11141, 10838, 10616, 10486, 8847, 8847, 8192, 6881, 5898,
    5424, 4915, 3932, 3932, 2621, 1311, 388, -535, -1147, -1700, -2252, -3909,
    -6259, -8608, -9320, -9664, 9696, 7512, 3604, 3075, 2545, 2058, 1644, 1231,
    801, 351, -98, -524, -918, -1311, -1311, -1311, -1545, -1638, -1638, -3277,
    -3490, -3702, -4352, -5243, -7209, -7537, -9175, -9175, -10158, -10813, -11141, -12452,
    9856, 5898, 5898, 5898, 4915, 4588, 4260, 2621, 2294, 328, -328, -1966,
    -3277, -4588, -4915, -5243, 7209, 3932, 3343, 2786, 2267, 1564, 328, -328,
    -655, -1966, -2573, -3112, -3604, -3638, -3662, -3662, 7864, 7209, 7209, 5571,
    5571, 4260, 3932, 1638, 937, 236, -218, -665, -1112, -1132, -1132, -1132,
    3604, 3105, 2469, 1638, 1638, 1147, 706, 328, 0, -1966, -2298, -2515,
    -2621, -3604, -5376, -5376, 3604, 1890, 959, 655, -1311, -1638, -1966, -5120,
    3604, 2621, 1311, -328, -655, -655, -2949, -4352, 2737, 2464, 1966, 0,
    -359, -729, -1184, -1638};

constexpr unsigned kPitchBits = 7;
constexpr unsigned kHeaderBits = 7;
constexpr unsigned kEnd = 0x7F;

} // namespace

void Tc8802::set_roms(std::span<const std::uint8_t> internal, std::span<const std::uint8_t> external) {
  internal_.assign(internal.begin(), internal.end());
  external_.assign(external.begin(), external.end());
}

void Tc8802::reset() {
  written_ = 0;
  condition_ = 0;
  conditions_ = 0;
  addresses_ = 0;
  address_ = 0;
  reading_ = 0;
  turned_ = false;
  data_ = 0;
  noise_ = 1;
  stop();
}

// ---- the computer's side ----
void Tc8802::write(std::uint8_t value) {
  constexpr unsigned kStart = 0x80;
  constexpr unsigned kComputer = 0x40;
  const bool rises = (value & kStart) != 0 && (written_ & kStart) == 0;
  written_ = value;
  if (rises && (value & kComputer) != 0) {
    command(value & 0x3FU);
  }
}

void Tc8802::command(unsigned selected) {
  constexpr int kAddressNibbles = 5;
  constexpr int kConditionNibbles = 2;
  constexpr std::uint32_t kNibbles = 0x1FFFFF;
  enum : unsigned { kAddress, kCondition, kRead, kSpeak };
  const unsigned kind = selected >> 4;
  const unsigned nibble = selected & 0x0F;
  const auto put = [nibble](auto& into, std::uint8_t& count, int most) {
    if (count < most) {
      const int shift = 4 * count++;
      into = static_cast<std::remove_reference_t<decltype(into)>>((into & ~(0xFU << shift)) | nibble << shift);
    }
  };
  // any other command ends a row of nibbles, or of reads
  if (kind != kAddress) {
    addresses_ = 0;
  }
  if (kind != kCondition) {
    conditions_ = 0;
  }
  if (kind != kRead) {
    turned_ = false;
  }
  switch (kind) {
  case kAddress:
    put(address_, addresses_, kAddressNibbles);
    reading_ = address_ << 1;
    break;
  case kCondition:
    put(condition_, conditions_, kConditionNibbles);
    break;
  case kRead:
    if (turned_) {
      data_ = static_cast<std::uint8_t>(rom_nibble(reading_));
      reading_ = (reading_ + 1) & kNibbles;
    }
    turned_ = true;
    break;
  default:
    if ((nibble & 8) == 0) {
      start();
    } else {
      stop();
      condition_ = 0;
      address_ = 0;
      reading_ = 0;
    }
    break;
  }
}

unsigned Tc8802::rom_nibble(std::uint32_t address) const {
  const std::size_t place = address >> 1;
  unsigned value = 0xFF;
  if ((condition_ & kExternal) != 0) {
    value = place < external_.size() ? external_[place] : value;
  } else if (!internal_.empty()) {
    value = internal_[place % internal_.size()];
  }
  return (address & 1) != 0 ? value >> 4 : value & 0x0F;
}

// ---- the frames ----
std::size_t Tc8802::stages() const { return (condition_ & (kEight | kFiftyBits)) != 0 ? 8 : kStages; }

unsigned Tc8802::take_bits(int count) {
  constexpr std::uint32_t kMask = 0x7FFFFF;
  unsigned value = 0;
  for (int at = 0; at < count; ++at) {
    value |= (rom_nibble(bit_ >> 2) >> (bit_ & 3) & 1U) << at;
    bit_ = (bit_ + 1) & kMask;
  }
  return value;
}

void Tc8802::start() {
  stop();
  speaking_ = true;
  bit_ = address_ << 3;
  stopping_ = !next_frame();
}

void Tc8802::stop() {
  speaking_ = false;
  stopping_ = false;
  sample_ = 0;
  pitch_count_ = 0;
  pitch_ = 0;
  glottal_ = {};
  indices_ = {};
  present_ = 0;
  from_ = {};
  to_ = {};
  delay_ = {};
}

bool Tc8802::next_frame() {
  constexpr unsigned kRepeats = 1;
  constexpr unsigned kKeepsPitch = 2;
  constexpr std::uint8_t kUnvoicedStages = 4;
  constexpr unsigned kShortest = 32; // codes under it go on from 128
  from_ = to_;
  sample_ = 0;
  const unsigned header = take_bits(kHeaderBits);
  if (header == kEnd || header == 0) {
    to_[0] = 0;
    return header == 0;
  }
  if ((header & kKeepsPitch) == 0) {
    pitch_ = static_cast<std::uint8_t>(take_bits(kPitchBits));
  }
  to_[0] = kEnergy[header >> 2];
  to_[1] = pitch_ != 0 ? static_cast<std::int32_t>(((pitch_ - kShortest) & 0x7F) + kShortest) : 0;
  if ((header & kRepeats) == 0) {
    present_ = pitch_ != 0 ? static_cast<std::uint8_t>(stages()) : kUnvoicedStages;
    for (std::size_t stage = 0; stage < present_; ++stage) {
      indices_[stage] = static_cast<std::uint8_t>(take_bits(kBits[stage]));
    }
  }
  for (std::size_t stage = 0; stage < kStages; ++stage) {
    to_[stage + 2] = stage < present_ ? kCoefficients[kOffsets[stage] + indices_[stage]] : 0;
  }
  return true;
}

// ---- the sound ----
std::int32_t Tc8802::next_sample() {
  const int length = (condition_ & kShort) != 0 ? 100 : 200;
  if (sample_ >= length) {
    if (stopping_) {
      stop();
      return 0;
    }
    stopping_ = !next_frame();
  }
  const int step = sample_ * kSteps / length;
  std::array<std::int32_t, kValues> now{};
  for (std::size_t index = 0; index < now.size(); ++index) {
    now[index] = (from_[index] * (kSteps - step) + to_[index] * step) / kSteps;
  }
  ++sample_;

  // what the voice's cords make, or the breath
  noise_ = static_cast<std::uint16_t>(noise_ >> 1 | ((noise_ ^ noise_ >> 1) & 1) << 14);
  std::int32_t output = (noise_ & 1) != 0 ? kSource : -kSource;
  if (to_[1] != 0) {
    const std::int32_t period = std::max(1, from_[1] != 0 ? now[1] : to_[1]); // it doesn't climb from nothing
    pitch_count_ = static_cast<std::uint16_t>((pitch_count_ + 1) % period);
    if ((condition_ & kSourceB) != 0) {
      output = (pitch_count_ == 0 ? kPulse : 0) + (glottal_[0] * 778 - glottal_[1] * 148) / 1024;
      glottal_[1] = glottal_[0];
      glottal_[0] = output;
    } else {
      output = kSource - std::abs(pitch_count_ * 4 * kSource / period - 2 * kSource);
    }
  }
  output = output * now[0] / kFullEnergy;

  // the mouth: a lattice, from the last coefficient to the first
  const std::size_t count = stages();
  for (std::size_t stage = count; stage-- > 0;) {
    const std::int64_t reflection = now[stage + 2];
    output = std::clamp(output - static_cast<std::int32_t>(reflection * delay_[stage] / kOne), -kOne, kLimit);
    if (stage + 1 < count) {
      delay_[stage + 1] = delay_[stage] + static_cast<std::int32_t>(reflection * output / kOne);
    }
  }
  delay_[0] = output;
  return output;
}

void Tc8802::run_to(int time, StereoSynth& synth) {
  const auto set = [&](int at, std::int32_t level) {
    if (level != level_) {
      synth.add_delta(static_cast<std::uint32_t>(std::max(0, at)), level - level_, level - level_);
      level_ = level;
    }
  };
  if (time <= time_) {
    return;
  }
  if (!speaking_) {
    set(time_, 0);
    phase_ = 0;
    time_ = time;
    return;
  }
  phase_ += static_cast<std::int64_t>(time - time_) * kSampleRate;
  time_ = time;
  while (phase_ >= clock_) {
    phase_ -= clock_;
    const auto at = static_cast<int>(time - phase_ / kSampleRate);
    set(at, speaking_ ? next_sample() * volume_ / 100 : 0);
  }
}

void Tc8802::end_frame(int time, StereoSynth& synth) {
  run_to(time, synth);
  time_ = 0;
}

void Tc8802::sync_state(emu::StateArchive& archive) {
  archive.section("tc8802", 1, [&] {
    archive.sync("phase", phase_);
    archive.sync("level", level_);
    archive.sync("written", written_);
    archive.sync("condition", condition_);
    archive.sync("conditions", conditions_);
    archive.sync("addresses", addresses_);
    archive.sync("address", address_);
    archive.sync("reading", reading_);
    archive.sync("turned", turned_);
    archive.sync("data", data_);
    archive.sync("speaking", speaking_);
    archive.sync("stopping", stopping_);
    archive.sync("bit", bit_);
    archive.sync("sample", sample_);
    archive.sync("pitch_count", pitch_count_);
    archive.sync("pitch", pitch_);
    archive.sync("noise", noise_);
    archive.sync_array("glottal", std::span(glottal_));
    archive.sync_array("indices", std::span(indices_));
    archive.sync("present", present_);
    archive.sync_array("from", std::span(from_));
    archive.sync_array("to", std::span(to_));
    archive.sync_array("delay", std::span(delay_));
  });
  if (archive.is_reading()) {
    time_ = 0; // a state is taken between frames
    present_ = std::min<std::uint8_t>(present_, kStages);
    for (std::size_t stage = 0; stage < kStages; ++stage) {
      indices_[stage] = static_cast<std::uint8_t>(indices_[stage] & ((1U << kBits[stage]) - 1));
    }
  }
}

} // namespace vitrine::devices

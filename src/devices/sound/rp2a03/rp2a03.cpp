// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/rp2a03/rp2a03.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

constexpr std::array<std::array<std::uint16_t, 16>, 2> kNoisePeriods = {
    {{4, 8, 16, 32, 64, 96, 128, 160, 202, 254, 380, 508, 762, 1016, 2034, 4068},
     {4, 8, 14, 30, 60, 88, 118, 148, 188, 236, 354, 472, 708, 944, 1890, 3778}}};
constexpr std::array<std::array<std::uint16_t, 16>, 2> kSamplePeriods = {
    {{428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54},
     {398, 354, 316, 298, 276, 236, 210, 198, 176, 148, 132, 118, 98, 78, 66, 50}}};

// The cycles of a frame in which something happens: four quarters, of which the second and the last are halves too, and
// with five the last a good while later.
struct FrameTimes {
  std::int32_t first;
  std::int32_t second;
  std::int32_t third;
  std::int32_t fourth;
  std::int32_t fifth;
};
constexpr std::array<FrameTimes, 2> kFrameTimes = {
    {{7457, 14913, 22371, 29829, 37281}, {8313, 16627, 24939, 33253, 41565}}};

constexpr std::size_t other_place(std::size_t triangle, std::size_t noise, std::size_t samples) {
  return (triangle * 16 + noise) * 128 + samples;
}

} // namespace

void ApuEnvelope::sync_state(emu::StateArchive& archive) {
  archive.section("envelope", 1, [&] {
    archive.sync("rate", rate_);
    archive.sync("level", level_);
    archive.sync("left", left_);
    archive.sync("fixed", fixed_);
    archive.sync("loops", loops_);
    archive.sync("starts", starts_);
  });
}

void ApuLength::sync_state(emu::StateArchive& archive) {
  archive.section("length", 1, [&] {
    archive.sync("left", left_);
    archive.sync("before", before_);
    archive.sync("wanted", wanted_);
    archive.sync("enabled", enabled_);
    archive.sync("held", held_);
    archive.sync("next_held", next_held_);
    archive.sync("loads", loads_);
  });
}

// ---- a pulse ----
void ApuPulse::write(unsigned reg, std::uint8_t value) {
  switch (reg & 3) {
  case 0:
    duty_ = value >> 6;
    length_.hold((value & 0x20) != 0);
    envelope_.write(value);
    break;
  case 1:
    sweeps_ = (value & 0x80) != 0;
    sweep_rate_ = value >> 4 & 7;
    sweep_down_ = (value & 0x08) != 0;
    sweep_shift_ = value & 7;
    sweep_starts_ = true;
    break;
  case 2:
    period_ = static_cast<std::uint16_t>((period_ & 0x700) | value);
    break;
  default:
    period_ = static_cast<std::uint16_t>((period_ & 0x0FF) | (value & 7) << 8);
    length_.load(value >> 3);
    envelope_.start();
    step_ = 0;
    break;
  }
}

unsigned ApuPulse::target() const {
  const unsigned change = static_cast<unsigned>(period_) >> sweep_shift_;
  if (!sweep_down_) {
    return period_ + change;
  }
  // The first voice's adder lacks the carry that the second's has
  const unsigned down = change + (kind_ == Kind::First ? 1U : 0U);
  return period_ > down ? period_ - down : 0U;
}

void ApuPulse::half() {
  length_.tick();
  if (kind_ == Kind::NoSweep) {
    return;
  }
  if (sweep_left_ == 0 && sweeps_ && sweep_shift_ != 0 && !muted()) {
    period_ = static_cast<std::uint16_t>(target());
  }
  if (sweep_left_ == 0 || sweep_starts_) {
    sweep_left_ = sweep_rate_;
    sweep_starts_ = false;
  } else {
    --sweep_left_;
  }
}

void ApuPulse::sync_state(emu::StateArchive& archive, const char* tag) {
  archive.section(tag, 1, [&] {
    envelope_.sync_state(archive);
    length_.sync_state(archive);
    archive.sync("period", period_);
    archive.sync("left", left_);
    archive.sync("step", step_);
    archive.sync("duty", duty_);
    archive.sync("sweeps", sweeps_);
    archive.sync("sweep_down", sweep_down_);
    archive.sync("sweep_starts", sweep_starts_);
    archive.sync("sweep_rate", sweep_rate_);
    archive.sync("sweep_shift", sweep_shift_);
    archive.sync("sweep_left", sweep_left_);
  });
  duty_ &= 3;
  step_ &= 7;
  sweep_shift_ &= 7;
}

// ---- the whole ----
Rp2a03Sound::Rp2a03Sound(bool pal) : pal_(pal) {
  // The voices leave through resistors, so that several are less loud than their sum. The formulas are the ones on
  // nesdev.org: 95.88 / (8128 / n + 100), and 159.79 / (1 / (t / 8227 + n / 12241 + d / 22638) + 100).
  constexpr std::int64_t kFull = 65'535;
  constexpr std::int64_t kHundredth = 100;
  constexpr std::size_t kSums = 31;
  pulse_levels_.resize(kSums);
  for (std::size_t sum = 0; sum < kSums; ++sum) {
    const auto n = static_cast<std::int64_t>(sum);
    pulse_levels_[sum] = static_cast<std::int32_t>(9588 * kFull * n / ((8128 + 100 * n) * kHundredth));
  }
  constexpr std::int64_t kTriangle = 8227;
  constexpr std::int64_t kNoise = 12'241;
  constexpr std::int64_t kSample = 22'638;
  other_levels_.resize(other_place(16, 0, 0));
  for (std::int64_t triangle = 0; triangle < 16; ++triangle) {
    for (std::int64_t noise = 0; noise < 16; ++noise) {
      for (std::int64_t samples = 0; samples < 128; ++samples) {
        // Over the three divisors' product, and then all by a thousand, which keeps it within 64 bits
        constexpr std::int64_t kLess = 1000;
        const std::int64_t part =
            (triangle * kNoise * kSample + noise * kTriangle * kSample + samples * kTriangle * kNoise) / kLess;
        const std::int64_t whole = kTriangle * kNoise * kSample / kLess;
        other_levels_[other_place(static_cast<std::size_t>(triangle), static_cast<std::size_t>(noise),
                                  static_cast<std::size_t>(samples))] =
            static_cast<std::int32_t>(15'979 * kFull * part / ((whole + 100 * part) * kHundredth));
      }
    }
  }
  power_on();
}

void Rp2a03Sound::power_on() {
  odd_ = false;
  first_ = ApuPulse(ApuPulse::Kind::First);
  second_ = ApuPulse(ApuPulse::Kind::Second);
  triangle_length_ = {};
  triangle_period_ = triangle_left_ = 0;
  triangle_step_ = 0;
  line_length_ = line_left_ = 0;
  line_held_ = line_starts_ = false;
  noise_envelope_ = {};
  noise_length_ = {};
  noise_left_ = 0;
  noise_bits_ = 1;
  noise_rate_ = 0;
  noise_short_ = false;
  sample_rate_ = 0;
  sample_left_ = kSamplePeriods[pal_ ? 1 : 0][0];
  sample_loops_ = sample_tells_ = false;
  sample_start_ = sample_size_ = 0;
  sample_address_ = 0xC000;
  sample_buffer_ = 0;
  sample_there_ = false;
  sample_bits_ = 0;
  sample_bits_left_ = 8;
  sample_silent_ = true;
  sample_level_ = 0;
  frame_mode_ = 0;
  reset();
}

void Rp2a03Sound::reset() {
  write(0x15, 0);
  sample_bytes_ = 0;
  wants_sample_ = false;
  sample_wait_ = 0;
  sample_level_ &= 1;
  frame_interrupt_ = sample_interrupt_ = false;
  frame_at_ = 0;
  frame_wait_ = 0;
  write(0x17, frame_mode_);
}

void Rp2a03Sound::write(unsigned reg, std::uint8_t value) {
  switch (reg) {
  case 0x00:
  case 0x01:
  case 0x02:
  case 0x03:
    first_.write(reg, value);
    break;
  case 0x04:
  case 0x05:
  case 0x06:
  case 0x07:
    second_.write(reg, value);
    break;
  case 0x08:
    line_length_ = value & 0x7F;
    line_held_ = (value & 0x80) != 0;
    triangle_length_.hold(line_held_);
    break;
  case 0x0A:
    triangle_period_ = static_cast<std::uint16_t>((triangle_period_ & 0x700) | value);
    break;
  case 0x0B:
    triangle_period_ = static_cast<std::uint16_t>((triangle_period_ & 0x0FF) | (value & 7) << 8);
    triangle_length_.load(value >> 3);
    line_starts_ = true;
    break;
  case 0x0C:
    noise_length_.hold((value & 0x20) != 0);
    noise_envelope_.write(value);
    break;
  case 0x0E:
    noise_short_ = (value & 0x80) != 0;
    noise_rate_ = value & 15;
    break;
  case 0x0F:
    noise_length_.load(value >> 3);
    noise_envelope_.start();
    break;
  case 0x10:
    sample_tells_ = (value & 0x80) != 0;
    sample_loops_ = (value & 0x40) != 0;
    sample_rate_ = value & 15;
    sample_interrupt_ = sample_interrupt_ && sample_tells_;
    break;
  case 0x11:
    sample_level_ = value & 0x7F;
    break;
  case 0x12:
    sample_start_ = value;
    break;
  case 0x13:
    sample_size_ = value;
    break;
  case 0x15:
    first_.enable((value & 0x01) != 0);
    second_.enable((value & 0x02) != 0);
    triangle_length_.enable((value & 0x04) != 0);
    noise_length_.enable((value & 0x08) != 0);
    sample_interrupt_ = false;
    if ((value & 0x10) == 0) {
      sample_bytes_ = 0;
      wants_sample_ = false;
      sample_wait_ = 0;
    } else if (sample_bytes_ == 0) {
      start_samples();
      if (!sample_there_) {
        sample_wait_ = odd_ ? 3 : 2;
      }
    }
    break;
  case 0x17:
    frame_mode_ = value;
    if ((value & 0x40) != 0) {
      frame_interrupt_ = false;
    }
    frame_wait_ = odd_ ? 4 : 3;
    break;
  default:
    break;
  }
}

std::uint8_t Rp2a03Sound::peek_status() const {
  return static_cast<std::uint8_t>((first_.sounds() ? 0x01 : 0) | (second_.sounds() ? 0x02 : 0) |
                                   (triangle_length_.sounds() ? 0x04 : 0) | (noise_length_.sounds() ? 0x08 : 0) |
                                   (sample_bytes_ != 0 ? 0x10 : 0) | (frame_interrupt_ ? 0x40 : 0) |
                                   (sample_interrupt_ ? 0x80 : 0));
}
std::uint8_t Rp2a03Sound::read_status() {
  const std::uint8_t status = peek_status();
  frame_interrupt_ = false;
  return status;
}

void Rp2a03Sound::start_samples() {
  constexpr unsigned kBase = 0xC000;
  sample_address_ = static_cast<std::uint16_t>(kBase | static_cast<unsigned>(sample_start_) << 6);
  sample_bytes_ = static_cast<std::uint16_t>(static_cast<unsigned>(sample_size_) << 4 | 1U);
}

void Rp2a03Sound::take_sample(std::uint8_t value) {
  wants_sample_ = false;
  if (sample_bytes_ == 0) {
    return;
  }
  sample_buffer_ = value;
  sample_there_ = true;
  sample_address_ = static_cast<std::uint16_t>(sample_address_ == 0xFFFF ? 0x8000 : sample_address_ + 1);
  if (--sample_bytes_ == 0) {
    if (sample_loops_) {
      start_samples();
    } else if (sample_tells_) {
      sample_interrupt_ = true;
    }
  }
}

void Rp2a03Sound::quarter() {
  first_.quarter();
  second_.quarter();
  noise_envelope_.tick();
  if (line_starts_) {
    line_left_ = line_length_;
  } else if (line_left_ != 0) {
    --line_left_;
  }
  line_starts_ = line_starts_ && line_held_;
}
void Rp2a03Sound::half() {
  first_.half();
  second_.half();
  triangle_length_.tick();
  noise_length_.tick();
}

void Rp2a03Sound::tick_frame() {
  const FrameTimes& times = kFrameTimes[pal_ ? 1 : 0];
  const bool five = (frame_mode_ & 0x80) != 0;
  const bool silent = (frame_mode_ & 0xC0) != 0;
  ++frame_at_;
  if (frame_at_ == times.first || frame_at_ == times.third) {
    quarter();
  } else if (frame_at_ == times.second) {
    quarter();
    half();
  } else if (!five && frame_at_ >= times.fourth - 1) {
    frame_interrupt_ = frame_interrupt_ || !silent;
    if (frame_at_ == times.fourth) {
      quarter();
      half();
    } else if (frame_at_ > times.fourth) {
      frame_at_ = 0;
    }
  } else if (frame_at_ == times.fifth) {
    quarter();
    half();
  } else if (frame_at_ > times.fifth) {
    frame_at_ = 0;
  }
  if (frame_wait_ != 0 && --frame_wait_ == 0) {
    frame_at_ = 0;
    if (five) {
      quarter();
      half();
    }
  }
}

void Rp2a03Sound::tick_triangle() {
  if (triangle_left_ != 0) {
    --triangle_left_;
    return;
  }
  triangle_left_ = triangle_period_;
  if (triangle_length_.sounds() && line_left_ != 0) {
    triangle_step_ = (triangle_step_ + 1) & 31;
  }
}

void Rp2a03Sound::tick_noise() {
  if (noise_left_ != 0) {
    --noise_left_;
    return;
  }
  noise_left_ = static_cast<std::uint16_t>(kNoisePeriods[pal_ ? 1 : 0][noise_rate_] - 1);
  const unsigned bits = noise_bits_;
  const unsigned next = (bits ^ bits >> (noise_short_ ? 6 : 1)) & 1U;
  noise_bits_ = static_cast<std::uint16_t>(bits >> 1 | next << 14);
}

void Rp2a03Sound::tick_samples() {
  if (sample_wait_ != 0 && --sample_wait_ == 0) {
    wants_sample_ = sample_bytes_ != 0 && !sample_there_;
  }
  if (--sample_left_ != 0) {
    return;
  }
  sample_left_ = kSamplePeriods[pal_ ? 1 : 0][sample_rate_];
  if (!sample_silent_) {
    constexpr std::uint8_t kMost = 125;
    if ((sample_bits_ & 1) != 0) {
      sample_level_ = static_cast<std::uint8_t>(sample_level_ + (sample_level_ <= kMost ? 2 : 0));
    } else {
      sample_level_ = static_cast<std::uint8_t>(sample_level_ - (sample_level_ >= 2 ? 2 : 0));
    }
  }
  sample_bits_ >>= 1;
  if (--sample_bits_left_ == 0) {
    sample_bits_left_ = 8;
    sample_silent_ = !sample_there_;
    if (sample_there_) {
      sample_there_ = false;
      sample_bits_ = sample_buffer_;
      wants_sample_ = sample_bytes_ != 0;
    }
  }
}

void Rp2a03Sound::tick() {
  tick_frame();
  tick_triangle();
  tick_noise();
  tick_samples();
  if (odd_) {
    first_.tick();
    second_.tick();
  }
  first_.settle();
  second_.settle();
  triangle_length_.settle();
  noise_length_.settle();
  odd_ = !odd_;
}

int Rp2a03Sound::level(unsigned voices) const {
  constexpr unsigned kLast = 15;
  const std::size_t pulses = ((voices & 1) != 0 ? first_.level() : 0U) + ((voices & 2) != 0 ? second_.level() : 0U);
  const unsigned triangle = triangle_step_ <= kLast ? kLast - triangle_step_ : triangle_step_ - kLast - 1U;
  const unsigned noise = noise_length_.sounds() && (noise_bits_ & 1) == 0 ? noise_envelope_.loudness() : 0U;
  return pulse_levels_[pulses] +
         other_levels_[other_place((voices & 4) != 0 ? triangle : 0U, (voices & 8) != 0 ? noise : 0U,
                                   (voices & 16) != 0 ? sample_level_ : 0U)];
}

void Rp2a03Sound::sync_state(emu::StateArchive& archive) {
  archive.section("rp2a03", 1, [&] {
    archive.sync("odd", odd_);
    first_.sync_state(archive, "pulse1");
    second_.sync_state(archive, "pulse2");
    archive.section("triangle", 1, [&] {
      triangle_length_.sync_state(archive);
      archive.sync("period", triangle_period_);
      archive.sync("left", triangle_left_);
      archive.sync("step", triangle_step_);
      archive.sync("line_length", line_length_);
      archive.sync("line_left", line_left_);
      archive.sync("line_held", line_held_);
      archive.sync("line_starts", line_starts_);
    });
    archive.section("noise", 1, [&] {
      noise_envelope_.sync_state(archive);
      noise_length_.sync_state(archive);
      archive.sync("left", noise_left_);
      archive.sync("bits", noise_bits_);
      archive.sync("rate", noise_rate_);
      archive.sync("short", noise_short_);
    });
    archive.section("samples", 1, [&] {
      archive.sync("left", sample_left_);
      archive.sync("rate", sample_rate_);
      archive.sync("loops", sample_loops_);
      archive.sync("tells", sample_tells_);
      archive.sync("start", sample_start_);
      archive.sync("size", sample_size_);
      archive.sync("address", sample_address_);
      archive.sync("bytes", sample_bytes_);
      archive.sync("buffer", sample_buffer_);
      archive.sync("there", sample_there_);
      archive.sync("bits", sample_bits_);
      archive.sync("bits_left", sample_bits_left_);
      archive.sync("silent", sample_silent_);
      archive.sync("level", sample_level_);
      archive.sync("wants", wants_sample_);
      archive.sync("wait", sample_wait_);
      archive.sync("interrupt", sample_interrupt_);
    });
    archive.sync("frame_at", frame_at_);
    archive.sync("frame_wait", frame_wait_);
    archive.sync("frame_mode", frame_mode_);
    archive.sync("frame_interrupt", frame_interrupt_);
  });
  if (archive.is_reading()) {
    triangle_step_ &= 31;
    noise_rate_ &= 15;
    sample_rate_ &= 15;
    sample_level_ &= 0x7F;
    sample_left_ = std::max<std::uint16_t>(sample_left_, 1);
    sample_bits_left_ = std::clamp<std::uint8_t>(sample_bits_left_, 1, 8);
  }
}

} // namespace vitrine::devices

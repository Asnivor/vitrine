// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The sound part of Ricoh's 2A03 (2A07 in the PAL consoles), which has the Famicom's processor in it as well: two pulse
// voices, a triangle, noise, and samples that it fetches itself. See README.md.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// An envelope or a fixed loudness, as the pulses and the noise have it.
class ApuEnvelope {
public:
  void write(std::uint8_t value) {
    rate_ = value & 15;
    fixed_ = (value & 0x10) != 0;
    loops_ = (value & 0x20) != 0;
  }
  void start() { starts_ = true; }
  void tick() {
    constexpr std::uint8_t kFull = 15;
    if (starts_) {
      starts_ = false;
      level_ = kFull;
      left_ = rate_;
    } else if (left_ != 0) {
      --left_;
    } else {
      left_ = rate_;
      if (level_ != 0) {
        --level_;
      } else if (loops_) {
        level_ = kFull;
      }
    }
  }
  [[nodiscard]] unsigned loudness() const { return fixed_ ? rate_ : level_; }
  void sync_state(emu::StateArchive& archive);

private:
  std::uint8_t rate_ = 0;
  std::uint8_t level_ = 0;
  std::uint8_t left_ = 0;
  bool fixed_ = false;
  bool loops_ = false;
  bool starts_ = false;
};

// How long a voice still sounds.
class ApuLength {
public:
  void enable(bool on) {
    enabled_ = on;
    if (!on) {
      left_ = 0;
    }
  }
  // Both take effect after the cycle in which they are written, and a new length not at all if the old one was just
  // counted down.
  void load(unsigned index) {
    if (enabled_) {
      wanted_ = index;
      before_ = left_;
      loads_ = true;
    }
  }
  void hold(bool on) { next_held_ = on; }
  void tick() {
    if (left_ != 0 && !held_) {
      --left_;
    }
  }
  void settle() {
    if (loads_) {
      loads_ = false;
      if (left_ == before_) {
        left_ = kLengths[wanted_ & 31];
      }
    }
    held_ = next_held_;
  }
  [[nodiscard]] bool sounds() const { return left_ != 0; }
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::array<std::uint8_t, 32> kLengths = {10, 254, 20,  2,  40, 4,  80, 6,  160, 8,  60,
                                                            10, 14,  12,  26, 14, 12, 16, 24, 18,  48, 20,
                                                            96, 22,  192, 24, 72, 26, 16, 28, 32,  30};
  std::uint8_t left_ = 0;
  std::uint8_t before_ = 0;
  std::uint32_t wanted_ = 0;
  bool enabled_ = false;
  bool held_ = false;
  bool next_held_ = false;
  bool loads_ = false;
};

// A pulse voice. The MMC5 has two more of them, without the sweep.
class ApuPulse {
public:
  enum class Kind : std::uint8_t { First, Second, NoSweep };
  explicit ApuPulse(Kind kind) : kind_(kind) {}

  void write(unsigned reg, std::uint8_t value);
  void enable(bool on) { length_.enable(on); }
  [[nodiscard]] bool sounds() const { return length_.sounds(); }
  // Every second cycle of the processor's.
  void tick() {
    if (left_ == 0) {
      left_ = period_;
      step_ = (step_ - 1U) & 7U;
    } else {
      --left_;
    }
  }
  void quarter() { envelope_.tick(); }
  void half();
  void settle() { length_.settle(); }
  [[nodiscard]] unsigned level() const {
    constexpr std::array<std::uint8_t, 4> kShapes = {0x40, 0x60, 0x78, 0x9F};
    if (!length_.sounds() || muted() || (kShapes[duty_] >> (7U - step_) & 1U) == 0) {
      return 0;
    }
    return envelope_.loudness();
  }
  void sync_state(emu::StateArchive& archive, const char* tag);

private:
  [[nodiscard]] unsigned target() const;
  [[nodiscard]] bool muted() const {
    constexpr unsigned kLeast = 8;
    constexpr unsigned kMost = 0x7FF;
    return kind_ != Kind::NoSweep && (period_ < kLeast || (!sweep_down_ && target() > kMost));
  }

  Kind kind_;
  ApuEnvelope envelope_;
  ApuLength length_;
  std::uint16_t period_ = 0;
  std::uint16_t left_ = 0;
  std::uint32_t step_ = 0;
  std::uint8_t duty_ = 0;
  bool sweeps_ = false;
  bool sweep_down_ = false;
  bool sweep_starts_ = false;
  std::uint8_t sweep_rate_ = 0;
  std::uint8_t sweep_shift_ = 0;
  std::uint8_t sweep_left_ = 0;
};

class Rp2a03Sound {
public:
  explicit Rp2a03Sound(bool pal);

  void power_on();
  void reset(); // what the reset line does

  // Registers 00h to 13h, 15h and 17h of 4000h.
  void write(unsigned reg, std::uint8_t value);
  // 15h: which voices sound, and the interrupts, of which the frame's is answered by it. Bit 5 is nobody's.
  std::uint8_t read_status();
  [[nodiscard]] std::uint8_t peek_status() const;

  // One cycle of the processor's.
  void tick();
  [[nodiscard]] bool interrupt() const { return frame_interrupt_ || sample_interrupt_; }
  // The processor's cycles come in pairs. Samples are fetched in the first of one, sprites stored in the second.
  [[nodiscard]] bool second_half() const { return odd_; }

  // It wants a byte of a sample: from sample_address(), to be given to take_sample().
  [[nodiscard]] bool wants_sample() const { return wants_sample_; }
  [[nodiscard]] std::uint16_t sample_address() const { return sample_address_; }
  void take_sample(std::uint8_t value);

  // What the five make together, of 65535 at most. A voice that isn't in `voices` is silent: bits 0 to 4.
  [[nodiscard]] int level(unsigned voices = 0x1F) const;

  void sync_state(emu::StateArchive& archive);

private:
  void quarter();
  void half();
  void tick_frame();
  void tick_triangle();
  void tick_noise();
  void tick_samples();
  void start_samples();

  bool pal_;
  bool odd_ = false;
  ApuPulse first_{ApuPulse::Kind::First};
  ApuPulse second_{ApuPulse::Kind::Second};

  // The triangle.
  ApuLength triangle_length_;
  std::uint16_t triangle_period_ = 0;
  std::uint16_t triangle_left_ = 0;
  std::uint8_t triangle_step_ = 0;
  std::uint8_t line_length_ = 0; // its second length, which counts four times as fast
  std::uint8_t line_left_ = 0;
  bool line_held_ = false;
  bool line_starts_ = false;

  // The noise.
  ApuEnvelope noise_envelope_;
  ApuLength noise_length_;
  std::uint16_t noise_left_ = 0;
  std::uint16_t noise_bits_ = 1;
  std::uint8_t noise_rate_ = 0;
  bool noise_short_ = false;

  // The samples.
  std::uint16_t sample_left_ = 0; // cycles
  std::uint8_t sample_rate_ = 0;
  bool sample_loops_ = false;
  bool sample_tells_ = false;
  std::uint8_t sample_start_ = 0;
  std::uint8_t sample_size_ = 0;
  std::uint16_t sample_address_ = 0xC000;
  std::uint16_t sample_bytes_ = 0;
  std::uint8_t sample_buffer_ = 0;
  bool sample_there_ = false;
  std::uint8_t sample_bits_ = 0;
  std::uint8_t sample_bits_left_ = 8;
  bool sample_silent_ = true;
  std::uint8_t sample_level_ = 0;
  bool wants_sample_ = false;
  std::uint8_t sample_wait_ = 0;
  bool sample_interrupt_ = false;

  // The counter of the frame.
  std::int32_t frame_at_ = 0;
  std::uint8_t frame_wait_ = 0; // until a write to 17h begins it anew
  std::uint8_t frame_mode_ = 0; // as written
  bool frame_interrupt_ = false;

  std::vector<std::int32_t> pulse_levels_; // by the two pulses' sum
  std::vector<std::int32_t> other_levels_; // by triangle, noise and samples
};

} // namespace vitrine::devices

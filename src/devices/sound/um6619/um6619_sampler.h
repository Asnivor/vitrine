// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Grgo Ružičanin and funacan contributors
// Derived from: Funacan @ 7517ca0727 src/sound/{apu.h,apu.cpp,apu_mixer.cpp}
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// The sound of UMC's UM6619, the Super A'Can's other chip: sixteen voices that play samples of 8 bits out of the sound
// processor's memory, and a timer. Its registers are behind an address and a data port of the machine's.
class Um6619Sampler {
public:
  static constexpr int kSampleClocks = 80; // of the sound processor's
  static constexpr std::size_t kMemorySize = 0x10000;

  explicit Um6619Sampler(std::span<const std::uint8_t, kMemorySize> memory) : memory_(memory) {}

  void reset();
  // One clock. True when a sample is done.
  bool tick();
  [[nodiscard]] std::uint8_t read(std::uint8_t index); // some end their interrupt
  void write(std::uint8_t index, std::uint8_t value);

  [[nodiscard]] bool timer_interrupt() const { return timer_interrupt_; }
  [[nodiscard]] bool stream_interrupt() const { return stream_interrupt_; }
  // The last sample, in 16 bits.
  [[nodiscard]] int left() const { return out_[0]; }
  [[nodiscard]] int right() const { return out_[1]; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kVoices = 16;

  enum class Phase : std::uint8_t { Attack, Decay, Sustain, Release };
  struct Voice {
    bool playing = false;
    Phase phase = Phase::Attack;
    std::uint16_t at = 0;
    std::uint16_t end = 0;
    std::uint16_t fraction = 0;
    std::uint32_t level = 0;
  };

  // A voice's own register of the sixteen that are at `first`.
  [[nodiscard]] unsigned own(unsigned first, std::size_t voice) const { return registers_[first + voice]; }
  [[nodiscard]] unsigned start_of(std::size_t voice) const;
  [[nodiscard]] unsigned length_of(std::size_t voice) const;
  [[nodiscard]] int timer_clocks() const;
  void key(std::size_t voice, bool on);
  void run_voice(std::size_t voice);
  void run_envelope(std::size_t voice);

  std::span<const std::uint8_t, kMemorySize> memory_;
  std::array<std::uint8_t, 256> registers_{};
  std::array<Voice, kVoices> voices_{};
  int clock_ = 0; // of the sample
  std::array<int, 2> sum_{};
  std::array<int, 2> out_{};
  bool timer_runs_ = false;
  bool timer_half_ = false;
  int timer_left_ = 0;
  bool timer_interrupt_ = false;
  bool stream_interrupt_ = false;
};

} // namespace vitrine::devices

// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2025 StrikerX3 and Ymir contributors
// Derived from: Ymir @ d82da4045e libs/ymir-core/src/ymir/hw/scsp/{scsp.cpp,scsp_slot.cpp}, include/ymir/hw/scsp/*
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/scsp/scsp_dsp.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Yamaha's YMF292, "SCSP", the Saturn's sound chip: 32 slots that play samples from its 512K or modulate each other,
// a signal processor, three timers and the interrupts of the 68000 beside it.
class Scsp {
public:
  static constexpr int kClockHz = 22'579'200, kSampleRate = 44'100;
  static constexpr unsigned kSlots = 32, kClocksPerSlot = 16;
  static constexpr std::size_t kMemory = 0x80000;

  // The memory's contents stay.
  void reset();
  // Its work for one slot, 32 of which make a sample. True when a new sample is at its output.
  bool step();
  // The slot that the next step() begins with, and whether that step ends a sample
  [[nodiscard]] unsigned slot() const { return slot_; }
  [[nodiscard]] static constexpr bool ends_sample(unsigned slot) { return slot == 5; }
  [[nodiscard]] std::int16_t left() const { return output_[0]; }
  [[nodiscard]] std::int16_t right() const { return output_[1]; }
  // The CD's music, once a sample.
  void set_music(std::int16_t left, std::int16_t right);

  [[nodiscard]] std::span<std::uint8_t, kMemory> memory() { return std::span<std::uint8_t, kSpace>(memory_).first<kMemory>(); }
  // Even offsets below 1000h.
  [[nodiscard]] std::uint16_t read(std::uint32_t offset) const;
  void write(std::uint32_t offset, std::uint16_t value, std::uint16_t mask);

  // What the 68000 sees on its interrupt lines, and whether the console's side is asked for.
  [[nodiscard]] unsigned interrupt_level() const;
  [[nodiscard]] bool interrupts_wanted() const { return host_enabled_ != 0; }
  [[nodiscard]] bool interrupt() const { return (host_pending_ & host_enabled_) != 0; }

  void sync_state(emu::StateArchive& archive);

  void use_recompiler(bool on) { dsp_.use_recompiler(on); }

private:
  enum class Phase : std::uint8_t { Attack, Decay1, Decay2, Release };
  enum class Loop : std::uint8_t { Off, Normal, Reverse, Alternate };
  enum class Source : std::uint8_t { Memory, Noise, Silence, Unknown };

  struct Slot {
    std::array<std::uint16_t, 12> registers{};
    // Taken from them.
    std::uint32_t start;
    std::uint16_t loop_start, loop_end, turned;
    bool eight_bits, key, holds, links, bypasses, no_stack, direct, resets_wave;
    Loop loop;
    Source source;
    std::array<std::uint8_t, 4> rates;
    std::uint8_t decay_level, scaling, octave;
    std::uint8_t modulation_level, modulation_x, modulation_y;
    std::uint8_t total_level, wave_rate, tremolo, tremolo_shape, vibrato, vibrato_shape;
    std::uint8_t mix_level, mix_input, direct_level, direct_pan, effect_level, effect_pan;
    std::uint16_t frequency;
    std::uint32_t wrap;
    bool stuck;
    // Its state.
    bool active, reverse, looping;
    Phase phase;
    std::uint16_t level, heard_level;
    std::uint32_t sample, fraction, next_fraction;
    std::int16_t x, y;
    std::int32_t modulation;
    std::uint32_t wave_count;
    std::uint8_t wave_at, tremolo_now;
    std::int16_t first, second, output;
    std::int32_t attenuation;
  };
  struct Timer {
    std::uint8_t rate = 0, reload = 0, count = 0;
    bool loads = false;
  };

  static void decode(Slot& slot);
  void clear(Slot& slot);
  void key(Slot& slot);
  [[nodiscard]] std::int16_t sample_at(const Slot& slot, std::uint32_t sample, std::uint32_t fraction) const;
  [[nodiscard]] std::int32_t wave(unsigned shape, unsigned at, bool with_sign) const;
  void advance_phase(Slot& slot);
  void advance_sample(Slot& slot);
  void advance_envelope(Slot& slot);
  void fetch_first(Slot& slot);
  void fetch_second(Slot& slot, const Slot& next);
  void interpolate(Slot& slot);
  void attenuate(Slot& slot);
  void add(std::int32_t value, unsigned level, unsigned pan);
  void finish_sample();
  void raise(unsigned interrupt);
  void transfer();

  // The chip can address twice as much. Nothing is there, and the other half stays 0, so that voices needn't look.
  static constexpr std::size_t kSpace = kMemory * 2;
  std::vector<std::uint8_t> memory_ = std::vector<std::uint8_t>(kSpace);
  std::array<Slot, kSlots> slots_{};
  ScspDsp dsp_;
  std::array<std::int16_t, 64> stack_{};
  std::uint8_t stack_at_ = 0, slot_ = 0;
  std::uint32_t noise_ = 1;
  std::uint64_t samples_ = 0;
  bool key_asked_ = false, key_now_ = false, end_held_ = false;
  std::array<std::int32_t, 2> sum_{};
  std::array<std::int16_t, 2> output_{};
  std::uint8_t volume_ = 0, watched_ = 0;
  std::array<Timer, 3> timers_{};
  std::uint16_t enabled_ = 0, pending_ = 0, host_enabled_ = 0, host_pending_ = 0;
  std::array<std::uint8_t, 3> levels_{};
  std::uint32_t transfer_memory_ = 0;
  std::uint16_t transfer_register_ = 0, transfer_length_ = 0, transfer_mode_ = 0;
};

} // namespace vitrine::devices

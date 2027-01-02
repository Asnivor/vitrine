// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/dsp/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Sony's S-DSP, the voices of the Super Nintendo: eight channels of packed samples with envelopes, an echo with a
// filter, and noise, 32,000 times a second from the 64K that it shares with the SPC700.
//
// A sample takes 32 steps, and each reads and writes the memory and the registers as the chip does in that part of it.
class SDsp {
public:
  static constexpr int kSteps = 32;
  static constexpr std::size_t kMemorySize = 0x10000;

  explicit SDsp(std::span<std::uint8_t, kMemorySize> memory);

  void reset();
  [[nodiscard]] std::uint8_t read(unsigned address) const { return registers_[address & 0x7F]; }
  void write(unsigned address, std::uint8_t value);
  // One step; true if it finished a sample.
  bool step();
  [[nodiscard]] std::array<int, 2> sample() const { return sample_; }
  // The sound is switched off, that of a chip in the cartridge too.
  [[nodiscard]] bool muted() const { return muted_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kVoices = 8;
  static constexpr std::size_t kKept = 12; // samples of a voice
  static constexpr std::size_t kTaps = 8;

  enum class Envelope : std::uint8_t { Release, Attack, Decay, Sustain };

  struct Voice {
    std::array<std::int8_t, 2> volume{};
    std::uint16_t pitch = 0;
    std::uint8_t source = 0;
    std::uint8_t adsr0 = 0;
    std::uint8_t adsr1 = 0;
    std::uint8_t gain = 0;
    std::uint8_t level = 0; // for the register

    std::array<std::int16_t, kKept> samples{};
    std::uint8_t next = 0;     // where the next four go
    std::uint16_t place = 0;   // between the samples: 1000h is one
    std::uint16_t block = 0;   // the packed block's address
    std::uint8_t in_block = 1; // and the byte in it
    std::uint8_t starting = 0; // steps until a new note sounds
    Envelope phase = Envelope::Release;
    int envelope = 0;
    int unclipped = 0; // the envelope before it is held in its limits, for one kind of rise
    bool looped = false;
  };

  void run_voice(int stage, Voice& voice, std::size_t number);
  void read_directory(const Voice& voice);
  void read_block(const Voice& voice);
  void make_sample(Voice& voice, std::size_t number);
  void unpack(Voice& voice);
  void unpack_four(Voice& voice);
  void run_envelope(Voice& voice);
  [[nodiscard]] int interpolate(const Voice& voice) const;
  void mix(const Voice& voice, std::size_t number, std::size_t side);

  void run_common(int step);
  void take_keys();
  [[nodiscard]] int echo_tap(std::size_t side, std::size_t tap) const;
  void read_echo(std::size_t side);
  void write_echo(std::size_t side);
  void begin_echo();
  void add_taps(std::size_t first, std::size_t last);
  void end_echo_filter();
  void feed_echo();
  void move_echo();
  [[nodiscard]] int output(std::size_t side) const;
  [[nodiscard]] bool due(unsigned rate) const;

  [[nodiscard]] std::uint8_t peek(unsigned address) const { return memory_[address & 0xFFFF]; }
  [[nodiscard]] static bool has(std::uint8_t mask, std::size_t number) { return (mask >> number & 1) != 0; }

  std::span<std::uint8_t, kMemorySize> memory_;
  std::array<std::uint8_t, 0x80> registers_{};
  std::array<Voice, kVoices> voices_{};
  std::uint8_t step_ = 0;
  std::array<int, 2> sample_{};

  // ---- as the registers say, a bit for each voice ----
  std::uint8_t key_off_ = 0;
  std::uint8_t modulated_ = 0;
  std::uint8_t noisy_ = 0;
  std::uint8_t echoing_ = 0;
  // ---- and as the chip took them last ----
  std::uint8_t key_latch_ = 0;
  std::uint8_t keyed_on_ = 0;
  std::uint8_t keyed_off_ = 0;
  std::uint8_t now_modulated_ = 0;
  std::uint8_t now_noisy_ = 0;
  std::uint8_t now_echoing_ = 0;
  std::uint8_t ended_ = 0;

  bool silent_ = true; // all notes are cut
  bool muted_ = true;
  std::array<std::int8_t, 2> volume_{};
  std::array<int, 2> mixed_{};
  std::uint16_t counter_ = 0; // for the envelopes and the noise
  bool second_ = true;        // of two samples: the keys are taken in every other one
  std::uint8_t noise_rate_ = 0;
  std::uint16_t noise_ = 0x4000;

  // ---- what one step leaves for another ----
  std::uint8_t directory_ = 0;
  std::uint8_t now_directory_ = 0;
  std::uint8_t now_source_ = 0;
  std::uint16_t entry_ = 0;
  std::uint16_t next_block_ = 0;
  std::uint8_t header_ = 0;
  std::uint8_t packed_ = 0;
  std::uint8_t now_adsr0_ = 0;
  std::uint8_t level_ = 0;
  std::uint8_t top_ = 0; // the output's high byte
  std::uint16_t pitch_ = 0;
  int output_ = 0;

  // ---- the echo ----
  std::int8_t feedback_ = 0;
  std::array<std::int8_t, 2> echo_volume_{};
  std::array<std::int8_t, kTaps> taps_{};
  std::array<std::array<std::int16_t, kTaps>, 2> history_{};
  std::uint8_t history_at_ = 0;
  std::uint8_t echo_page_ = 0;
  std::uint8_t now_echo_page_ = 0;
  std::uint8_t delay_ = 0;
  bool echo_fixed_ = true; // it doesn't write to the memory
  bool now_echo_fixed_ = false;
  std::array<int, 2> echo_in_{};
  std::array<int, 2> echo_out_{};
  std::uint16_t echo_address_ = 0;
  std::uint16_t echo_at_ = 0;
  std::uint16_t echo_length_ = 0;
};

} // namespace vitrine::devices

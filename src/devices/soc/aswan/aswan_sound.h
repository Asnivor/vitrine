// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) Sour
// Derived from: Mesen2 @ b9fa69ddc6 Core/WS/APU/{WsApu,WsApuCh1,WsApuCh2,WsApuCh3,WsApuCh4,WsHyperVoice}.h
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/soc/aswan/aswan_video.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// The chip's sound: four channels that each play 32 steps of four bits out of the memory, of which the second can take
// samples instead, the third can slide and the fourth can be noise; and, in the later kinds, a voice of its own for
// headphones.
class AswanSound {
public:
  static constexpr int kSampleClocks = 128;
  struct Level {
    int left = 0;
    int right = 0;
  };

  AswanSound(AswanKind kind, std::span<const std::uint8_t> ram) : ram_(ram), kind_(kind) {}

  // Headphones in the socket switch the speaker off.
  void set_headphones(bool in) { headphones_ = in; }

  void power_on();
  void skip_boot();

  // A clock. True when its last one of a sample has passed, and level() is new.
  bool clock();
  // Which of the 128 the next one is.
  [[nodiscard]] int phase() const { return phase_; }
  // Of sixteen bits, more or less.
  [[nodiscard]] Level level() const { return level_; }

  // Ports 64-6B and 80-9F.
  [[nodiscard]] std::uint8_t read(unsigned port) const;
  void write(unsigned port, std::uint8_t value);
  // What the sound's DMA brings: for the voice, or for the second channel.
  void take_sample(std::uint8_t value, bool for_voice);

  // The console's button for the speaker: a step quieter, and round.
  void press_volume();
  [[nodiscard]] std::uint8_t volume_step() const { return speaker_now_; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Channel {
    std::uint16_t frequency = 0;
    std::uint16_t timer = 0;
    std::uint8_t position = 0;
    std::uint8_t volume = 0; // left, right
    int left = 0;
    int right = 0;
  };
  struct Voice {
    std::uint8_t control = 0;
    std::uint8_t routing = 0;
    std::uint8_t timer = 0;
    std::uint8_t left = 0;
    std::uint8_t right = 0;
    bool right_is_next = false;
    std::int16_t left_out = 0;
    std::int16_t right_out = 0;
  };
  enum Control : std::uint8_t { kSamples = 0x20, kSlide = 0x40, kNoise = 0x80 };

  [[nodiscard]] std::uint8_t loudest() const { return kind_ == AswanKind::Aswan ? 2 : 3; }
  [[nodiscard]] unsigned step_of(std::size_t channel) const;
  void set_level(std::size_t index);
  void slide();
  void turn_noise();
  void clock_voice();
  [[nodiscard]] std::int16_t scaled(std::uint8_t sample) const;
  void take_stereo(std::uint8_t sample);
  void mix();

  std::span<const std::uint8_t> ram_;
  AswanKind kind_;
  bool headphones_ = true;

  int phase_ = 0;
  std::array<Channel, 4> channels_{};
  Voice voice_;
  std::uint8_t control_ = 0;
  std::uint8_t output_ = 0;
  std::uint8_t waves_ = 0;
  std::uint8_t samples_ = 0; // how loud the second channel's go to each side
  std::uint8_t test_ = 0;
  std::uint8_t slide_by_ = 0;
  std::uint8_t slide_period_ = 0;
  std::uint8_t slide_timer_ = 0;
  std::uint16_t slide_clocks_ = 0;
  std::uint8_t noise_ = 0;
  std::uint16_t shift_ = 0;
  std::uint8_t speaker_ = 0;     // port 9E
  std::uint8_t speaker_now_ = 0; // and after the button
  Level level_{};
};

} // namespace vitrine::devices

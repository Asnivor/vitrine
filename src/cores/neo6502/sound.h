// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023 Paul Scott Robson and the other authors of the Neo6502 firmware (MIT)
//
// Derived from: neo6502-firmware @ a0bc7c9592
//               core/firmware/common/sources/interface/{sndmanager,sndcreator,sfxmanager}.cpp

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::neo6502 {

// Four channels of square waves or noise, each with a queue of notes, mixed into a pulse-width output of eight bits.
class Sound {
public:
  static constexpr int kChannels = 4;

  struct Note {
    std::uint16_t frequency = 0;
    std::uint16_t time = 0; // hundredths of a second
    std::int16_t slide = 0; // Hz each fiftieth of a second
    std::uint8_t noise = 0;
    std::uint8_t volume = 0;
  };

  void reset();
  void sync_state(emu::StateArchive& s);

  void tick();       // 50 times a second
  int next_sample(); // -127 to 127

  // Each returns the call's error byte.
  std::uint8_t reset_channel(int channel);
  std::uint8_t play(int channel, int frequency, int time, int slide, int type, int volume);
  std::uint8_t play_effect(int channel, int effect);
  void start_beep();
  [[nodiscard]] int notes(int channel) const; // those waiting and the one playing

private:
  static constexpr int kQueue = 32;

  struct Channel {
    std::array<Note, kQueue> queue{};
    std::int32_t queued = 0;
    bool playing = false;
    std::int32_t frequency = 0;
    std::int32_t slide = 0;
    std::uint8_t type = 0;
    std::uint8_t volume = 0;
    std::int32_t ticks_left = 0;
    // the wave
    std::int32_t limit = 0;
    std::int32_t count = 0;
    bool high = false;
    std::uint8_t wave_type = 0;
    std::uint8_t wave_volume = 0; // 0: off
    std::int32_t noise_at = 0;
  };

  static void next_note(Channel& channel);
  static void update(Channel& channel);

  std::array<Channel, kChannels> channels_{};
  std::int32_t active_ = 0; // channels in the last sample
};

} // namespace vitrine::neo6502

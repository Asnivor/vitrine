// SPDX-License-Identifier: GPL-3.0-only AND GPL-3.0-or-later
// Copyright (C) 2023-2025 kasami and the contributors of LoopyMSE and Gloopy
// Derived from: Gloopy @ a87f853d21 src/sound/loopysound.{h,cpp} and sound.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors

// NEC's uPD937, the chip of Casio's small keyboards, as the Loopy has it: 32 voices that play samples out of a ROM,
// told by MIDI and by the keys of a panel. See README.md.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

class Upd937 {
public:
  static constexpr std::size_t kRomSize = 0x80000;
  // Samples for each second: 192 times the pitch of its a.
  static constexpr int kRate = 442 * 192;

  // `rom` has to be kRomSize long, and stays the caller's. `clock` is what times are counted in, for each second.
  Upd937(std::span<const std::uint8_t> rom, int clock) : rom_(rom), clock_(clock) {}

  void reset(std::int64_t time);
  // Calls sample(time, left, right) for each sample up to `time`, with 16 bits.
  template <class Sample>
  void run_to(std::int64_t time, Sample&& sample) {
    while (next_ <= time) {
      const std::int64_t at = next_;
      make_sample();
      sample(at, out_[0], out_[1]);
    }
  }
  // These come after run_to() for the same time.
  void receive(std::uint8_t value);
  // The panel's keys: 01h demo, 02h three channels, 04h four, 08h rhythm, 10h on, 20h MIDI, and from 40h two switches
  // of three places for the volume. It wants to see them for a while.
  void set_panel(std::uint16_t keys, std::int64_t time);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kVoices = 32;
  static constexpr std::size_t kChannels = 4;

  struct Voice {
    std::uint8_t channel = 0;
    std::uint8_t note = 0;
    bool active = false;
    bool sustained = false;
    std::int32_t pitch = 0;
    // The volume and how it goes on
    std::int32_t volume = 0;
    std::int32_t volume_target = 0;
    std::int32_t volume_step = 0;
    std::int32_t volume_period = 1;
    std::int32_t volume_count = 0;
    bool falls = false;
    std::int32_t volume_curve = 0;
    std::int32_t volume_place = 0; // 16 and more after the key has been let go
    std::int32_t volume_delay = 0;
    std::int32_t volume_phase = 0;
    // The same for the pitch
    std::int32_t pitch_curve = 0;
    std::int32_t pitch_place = 0;
    std::int32_t pitch_delay = 0;
    std::int32_t pitch_offset = 0;
    std::int32_t pitch_step = 0;
    std::int32_t pitch_target = 0;
    // The sample
    std::int32_t end = 0;
    std::int32_t loop = 0;
    std::int32_t place = 0;
    std::int32_t part = 0; // of 8000h, to the next value
    std::int32_t last = 0;
    std::int32_t current = 0;
  };
  struct Channel {
    bool hears = false;
    bool sustains = false;
    std::uint8_t first = 0;
    std::uint8_t count = 0;
    std::uint8_t next = 0;
    std::uint8_t program = 0;
    std::int32_t bend = 0;
  };

  [[nodiscard]] int byte(int place) const { return rom_[static_cast<std::size_t>(place) & (kRomSize - 1)]; }
  [[nodiscard]] int word(int place) const { return byte(place) | byte(place + 1) << 8; }
  [[nodiscard]] int long_word(int place) const { return word(place) | byte(place + 2) << 16; }
  [[nodiscard]] int table(int index) const { return word(index * 2) * 32; }

  void make_sample();
  void move_volumes();
  void move_pitches();
  void next_volume(Voice& voice);
  void next_pitch(Voice& voice);
  void set_ramp(Voice& voice, int rate) const;
  void play(Voice& voice);
  void mix();

  void share_out(bool several, bool all);
  void silence(bool first_program);
  void press_panel(std::uint16_t keys);
  void take_message();
  void key_down(Channel& channel, int note);
  void key_up(Channel& channel, int note);
  void choose(Channel& channel, int program);
  void sustain(Channel& channel, bool on);
  [[nodiscard]] std::span<Voice> voices_of(const Channel& channel) {
    return std::span(voices_).subspan(channel.first, channel.count);
  }
  [[nodiscard]] Voice& free_voice(Channel& channel);

  std::span<const std::uint8_t> rom_;
  int clock_;
  std::int64_t next_ = 0; // sample
  std::int32_t next_part_ = 0;
  std::array<Voice, kVoices> voices_{};
  std::array<Channel, kChannels> channels_{};
  std::uint32_t volume_clock_ = 0;
  std::int32_t pitch_clock_ = 0;

  // The panel
  std::array<std::uint8_t, 2> sliders_{4, 4};
  std::uint16_t panel_ = 0;
  std::int64_t panel_at_ = 0; // when it will have been seen
  bool panel_new_ = false;
  std::uint8_t keys_ = 0;
  bool on_ = false;
  bool demo_ = false;
  std::uint8_t arrangement_ = 0; // 0 a keyboard, 1 one channel, 3 and 4 several

  // MIDI
  std::uint8_t status_ = 0;
  std::uint8_t running_status_ = 0;
  std::uint8_t values_ = 0;
  std::array<std::uint8_t, 2> value_{};

  // The filter behind it
  std::array<std::array<std::int64_t, 4>, 2> filter_{};
  std::array<std::int32_t, 2> mixed_{};
  std::array<std::int32_t, 2> out_{};
};

} // namespace vitrine::devices

// SPDX-License-Identifier: LGPL-3.0-only AND GPL-3.0-or-later
// Copyright (c) Vitamin/CAIG (ZXTune)
// Derived from: ZXTune src/formats/chiptune/aym/protracker3_compiled.cpp, protracker3_detail.h,
//               src/module/players/aym/vortex.cpp, aym_base_track.cpp, freq_tables.cpp
//               (https://github.com/vitamin-caig/zxtune, LGPL-3.0)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::ay {

// A ProTracker 3 module (.pt3: ProTracker 3.x and Vortex Tracker II, the commonest Spectrum tracker
// format), read whole. Patterns stay as their byte streams: the player decodes them as it goes, as
// the original replay routine does.
struct Pt3Module {
  struct SampleLine {
    int level = 0;
    int volume_slide = 0;      // -1, 0, +1 per line
    bool tone_mask = false;    // the tone off
    int tone_offset = 0;
    bool keep_tone_offset = false;
    bool noise_mask = false;   // the noise off; its offset then moves the envelope
    bool envelope_mask = false;
    int noise_or_envelope_offset = 0;
    bool keep_noise_or_envelope_offset = false;
  };
  struct Sample {
    std::vector<SampleLine> lines;
    std::size_t loop = 0;
  };
  struct Ornament {
    std::vector<std::int8_t> lines;
    std::size_t loop = 0;
  };

  std::string title, author, program;  // program: "ProTracker 3.5" / "Vortex Tracker II 1.0"
  int version = 6;                     // the 3.x minor version: tables and quirks depend on it
  int note_table = 0;                  // 0 ProTracker, 1 SoundTracker, 2 ASM, 3 real, 4 natural
  int tempo = 3;
  std::vector<int> positions;          // pattern numbers
  std::size_t loop = 0;
  std::vector<std::array<std::size_t, 3>> patterns;  // each channel's stream, as offsets into `data`
  std::array<Sample, 32> samples;
  std::array<Ornament, 16> ornaments;
  std::vector<std::uint8_t> data;      // the module's bytes
};

// Reads a .pt3 file; nullopt with `error` if it isn't one.
[[nodiscard]] std::optional<Pt3Module> parse_pt3(std::span<const std::uint8_t> bytes, std::string* error = nullptr);
// How many frames the module plays before it first comes back to its loop point (its length), up to
// `limit` (0 if it never does by then).
[[nodiscard]] std::uint32_t pt3_length(const Pt3Module& module, std::uint32_t limit = 50 * 60 * 30);

// Plays a module a frame at a time (50 Hz): the AY's registers for each frame. The state is the player's
// alone: it is saved and loaded with sync_state for the machine's savestates.
class Pt3Player {
public:
  explicit Pt3Player(const Pt3Module* module = nullptr) { reset(module); }
  void reset(const Pt3Module* module);
  // The module again after a state is loaded (the state holds the player, not the module).
  void attach(const Pt3Module* module) { m_ = module; }

  struct Frame {
    std::array<std::uint8_t, 14> registers{};  // R0-R13
    bool write_envelope_shape = false;          // R13 is written (which restarts the envelope)
  };
  Frame next_frame();
  // How many times the song has come back to its loop point.
  [[nodiscard]] int loops() const { return loops_; }

  void sync_state(emu::StateArchive& ar);

private:
  struct Slider {
    int period = 0, value = 0, counter = 0, delta = 0;
    bool update() {
      if (counter != 0 && --counter == 0) {
        value += delta;
        counter = period;
        return true;
      }
      return false;
    }
    void reset() { counter = 0, value = 0; }
  };
  struct Channel {
    // the pattern stream
    std::size_t offset = 0;
    int skip_period = 0, skip_counter = 0;
    // the playing state
    bool enabled = false, envelope = false;
    int note = 0, sample = 1, sample_pos = 0, ornament = 0, ornament_pos = 0, volume = 15, volume_slide = 0;
    Slider tone_slider;
    int sliding_target = -1, sliding_delta = 0;
    int tone_accumulator = 0, envelope_sliding = 0, noise_sliding = 0;
    int vibrate_counter = 0, vibrate_on = 0, vibrate_off = 0;
  };
  void start_position();
  void read_line(Frame& frame);
  void read_channel(Channel& c, Frame& frame);
  void synthesize(Channel& c, int index, Frame& frame, int& envelope_addon);
  [[nodiscard]] int frequency(int half_tone) const;

  const Pt3Module* m_ = nullptr;
  std::array<Channel, 3> channels_{};
  std::size_t position_ = 0;
  int tempo_ = 3, tempo_counter_ = 1;
  int envelope_base_ = 0, noise_base_ = 0, noise_addon_ = 0;
  Slider envelope_slider_;
  int loops_ = 0;
  bool first_line_ = true;
  // The registers as last written: a silent channel's tone isn't written, so it keeps its last value
  // (as the replay routine, and ZXTune, leave it).
  std::array<std::uint8_t, 14> registers_{};
};

} // namespace vitrine::cores::ay

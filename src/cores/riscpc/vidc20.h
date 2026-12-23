// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/riscpc/time.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::riscpc {

// The VIDC20, and the same part of the ARM7500: the picture a line at a time, and the sound. Written from the VIDC20
// data sheet (ARM DDI 0030) and the ARM7500FE's, chapters 12 to 15. The machine fetches its data: it has no addresses.
class Vidc20 {
public:
  static constexpr int kCursorBytes = 16; // for two lines
  static constexpr int kSoundBytes = 16;

  // `reference` is the clock that the pixel clock is made from, in MHz.
  explicit Vidc20(int reference);

  void write(std::uint32_t value);

  // ---- The picture ----
  // Before draw_line(): how many bytes of the screen this line shows, and whether it needs more of the pointer.
  [[nodiscard]] int line_bytes() const;
  [[nodiscard]] bool wants_cursor() const;
  void draw_line(std::span<const std::uint8_t> data, std::span<const std::uint8_t> cursor, bool video_on);
  // On to the next line; true at the frame's end.
  bool next_line();
  // The time the line before took, to the tick.
  std::int64_t take_line_time();
  [[nodiscard]] bool flyback() const;
  // The part of a line's time that the screen's data is wanted in, of 256.
  [[nodiscard]] int line_share() const;
  [[nodiscard]] int line() const { return line_; }

  [[nodiscard]] std::int64_t line_centihz() const;
  [[nodiscard]] std::int64_t field_centihz() const { return line_centihz() / lines(); }
  [[nodiscard]] std::int64_t frame_ns() const;
  // The frame's length as a fraction of a second.
  [[nodiscard]] std::int64_t frame_numerator() const { return std::int64_t{width()} * lines() * clock_divider(); }
  [[nodiscard]] std::int64_t frame_denominator() const { return clock_rate(); }

  [[nodiscard]] emu::VideoView video() const;
  [[nodiscard]] emu::VideoView blank_video() const;

  // ---- The sound ----
  // When the queue of bytes will have been played.
  [[nodiscard]] std::int64_t sound_event() const;
  // Plays the queue up to now; true if it is then empty and it is time for more, which fill_sound() gives it (nothing,
  // if there is nothing).
  bool play_sound(std::int64_t time);
  void fill_sound(std::span<const std::uint8_t> bytes);
  // The CD-ROM drive's sound, which the board adds to it.
  void set_line_in(std::int64_t time, int left, int right);
  emu::AudioView end_audio(std::int64_t time);

  void sync_state(emu::StateArchive& archive);

  // An 8-bit sample's level, of 3952 at the most.
  [[nodiscard]] static int amplitude(unsigned sample);

private:
  static constexpr int kPitch = 2048;
  static constexpr int kRows = 1536;
  static constexpr int kTubeWidth = 640;
  static constexpr int kTubeHeight = 480;

  // The timing registers in their order, those of the lines after those of the pixels.
  enum Timing : unsigned {
    kHorizontalCycle,
    kHorizontalSync,
    kHorizontalBorder,
    kHorizontalDisplay,
    kHorizontalEnd,
    kHorizontalBorderEnd,
    kHorizontalCursor,
    kHorizontalInterlace,
    kVerticalCycle,
    kVerticalSync,
    kVerticalBorder,
    kVerticalDisplay,
    kVerticalEnd,
    kVerticalBorderEnd,
    kVerticalCursor,
    kVerticalCursorEnd,
    kTimings
  };

  [[nodiscard]] int width() const { return timing_[kHorizontalCycle]; }
  [[nodiscard]] int lines() const { return timing_[kVerticalCycle]; }
  [[nodiscard]] int bits_per_pixel() const;
  [[nodiscard]] std::int64_t clock_rate() const;    // of the source, in Hz times the synthesiser's multiplier
  [[nodiscard]] std::int64_t clock_divider() const; // what that is to be divided by
  [[nodiscard]] bool in_display() const { return line_ >= timing_[kVerticalDisplay] && line_ < timing_[kVerticalEnd]; }
  [[nodiscard]] bool serial_sound() const { return (sound_control_ & 6) == 2; }
  [[nodiscard]] bool analog_sound() const { return (sound_control_ & 4) != 0; }
  void draw_pixels(std::uint32_t* row, int from, int to, std::span<const std::uint8_t> data) const;
  void set_level(std::int64_t time, int left, int right);
  [[nodiscard]] std::int64_t sound_clock() const {
    return (sound_control_ & 1) != 0 ? std::int64_t{reference_} * 1'000'000 : 11'289'600;
  }

  int reference_;
  std::array<int, kTimings> timing_{};
  std::array<std::uint32_t, 256> palette_{}; // as the screen has them: 0xFFRRGGBB
  std::array<std::uint32_t, 4> cursor_palette_{}; // the border, then the pointer's three
  std::uint8_t palette_index_ = 0;
  std::uint32_t control_ = 0;
  std::uint32_t external_ = 0;
  std::uint32_t synthesiser_ = 0;
  std::uint32_t data_control_ = 0;
  int line_ = 0;
  std::int64_t line_remainder_ = 0;

  std::array<std::uint8_t, 8> stereo_{};
  std::uint8_t sound_frequency_ = 0;
  std::uint8_t sound_control_ = 0;
  std::array<std::uint8_t, kSoundBytes> queue_{};
  int queued_ = 0;    // bytes there were
  int played_ = 0;    // and how many have gone
  std::int64_t sound_time_ = 0; // when the queue is next looked at
  std::int64_t sound_remainder_ = 0;
  std::int64_t audio_start_ = 0;
  int left_ = 0;
  int right_ = 0;
  std::array<int, 2> line_in_{};
  devices::StereoSynth synth_{4096};

  std::vector<std::uint32_t> pixels_; // drawn again with each frame, so not state
};

} // namespace vitrine::cores::riscpc

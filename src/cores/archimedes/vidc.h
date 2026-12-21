// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/archimedes/memc.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "emu/types.h"

namespace vitrine::cores::archimedes {

// VL86C310. The A310's 24 MHz crystal supplies the pixel and sound clocks.
// Advance in MEMC clocks, sampling the palette as the beam passes each pixel.
// VLSI Family Data Manual, chapter 5, table 1 and figures 3-27.
class Vidc {
public:
  enum Register : unsigned {
    Border = 0x40,
    Cursor1 = 0x44,
    Cursor2 = 0x48,
    Cursor3 = 0x4c,
    Stereo7 = 0x60,
    Stereo0 = 0x64,
    HorizontalCycle = 0x80,
    HorizontalSync = 0x84,
    HorizontalBorder = 0x88,
    HorizontalDisplay = 0x8c,
    HorizontalEnd = 0x90,
    HorizontalBorderEnd = 0x94,
    HorizontalCursor = 0x98,
    VerticalCycle = 0xa0,
    VerticalSync = 0xa4,
    VerticalBorder = 0xa8,
    VerticalDisplay = 0xac,
    VerticalEnd = 0xb0,
    VerticalBorderEnd = 0xb4,
    VerticalCursor = 0xb8,
    VerticalCursorEnd = 0xbc,
    SoundFrequency = 0xc0,
    Control = 0xe0
  };
  Vidc();
  void write(std::uint32_t value);
  void advance(unsigned clocks, Memc& memory, std::span<const std::uint8_t> ram);
  bool flyback() const { return line_ < timing(VerticalDisplay) + 1 || line_ >= timing(VerticalEnd) + 1; }
  unsigned frames() const { return frames_; }
  unsigned period() const;
  // The signal's line and field rates (hundredths of a hertz) and a frame's length (ns), as the VIDC is set now.
  std::int64_t line_centihz() const { return std::int64_t{rate()} * 100'000'000 / width(); }
  std::int64_t field_centihz() const { return line_centihz() / height(); }
  std::int64_t frame_ns() const { return std::int64_t{width()} * height() * 1000 / rate(); }
  // The picture of a monitor showing nothing: black, 4:3.
  emu::VideoView blank_video() const;
  emu::VideoView video() const;
  emu::AudioView end_audio();
  void sync_state(emu::StateArchive& archive);
  static int amplitude(unsigned sample);

private:
  static constexpr unsigned kPitch = 2048;
  // The display size every mode is shown at: the monitor's 4:3 tube (see video()).
  static constexpr int kTubeWidth = 640;
  static constexpr int kTubeHeight = 480;
  static constexpr unsigned kLines = 1024;
  std::array<unsigned, 64> registers_{};
  std::vector<std::uint32_t> pixels_;
  unsigned line_ = 0;
  unsigned column_ = 0;
  unsigned phase_ = 0;
  unsigned frames_ = 0;
  unsigned data_ = 0;
  unsigned remaining_ = 0;
  unsigned cursor_ = 0;
  unsigned audio_time_ = 0;
  unsigned sample_phase_ = 0;
  unsigned sample_index_ = 16;
  unsigned sound_ = 0;
  int left_ = 0;
  int right_ = 0;
  devices::StereoSynth synth_{4096};

  unsigned timing(Register index) const { return (registers_[index / 4] >> 14) & 1023; }
  unsigned depth() const { return 1u << ((registers_[Control / 4] >> 2) & 3); }
  unsigned rate() const;
  unsigned width() const { return 2 * (timing(HorizontalCycle) + 1); }
  unsigned height() const { return timing(VerticalCycle) + 1; }
  unsigned colour(unsigned index, bool direct) const;
  void draw(unsigned end, Memc& memory, std::span<const std::uint8_t> ram);
  void sample(Memc& memory, std::span<const std::uint8_t> ram);
};

} // namespace vitrine::cores::archimedes

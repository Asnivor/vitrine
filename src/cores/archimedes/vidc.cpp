// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/archimedes/vidc.h"

#include <algorithm>
#include <vector>

namespace vitrine::cores::archimedes {

Vidc::Vidc() : pixels_(kPitch * kLines, 0xff000000) {
  // Stable blank raster until the ROM has programmed the timing chain.
  registers_[HorizontalCycle / 4] = 255 << 14;
  registers_[VerticalCycle / 4] = 311 << 14;
  registers_[HorizontalBorder / 4] = 31 << 14;
  registers_[HorizontalBorderEnd / 4] = 255 << 14;
  registers_[VerticalBorder / 4] = 15 << 14;
  registers_[VerticalBorderEnd / 4] = 303 << 14;
  synth_.set_rates(8000000, emu::kAudioSampleRate);
}

void Vidc::write(std::uint32_t value) {
  if ((value >> 24) == SoundFrequency) {
    sample_phase_ = 0;
  }
  registers_[value >> 26] = value & 0xffffff;
}

unsigned Vidc::rate() const {
  constexpr unsigned kPixelMHz[] = {8, 12, 16, 24};
  return kPixelMHz[registers_[Control / 4] & 3];
}

unsigned Vidc::period() const { return width() * height() * 8 / rate(); }

unsigned Vidc::colour(unsigned index, bool direct) const {
  auto rgb = registers_[direct ? index & 15 : index];
  if (direct) {
    // Figure 6. L7 supplies blue bit 3, L6:L5 green bits 3:2 and L4 red bit 3.
    rgb = (rgb & 0x737) | ((index & 128) << 4) | ((index & 96) << 1) | ((index & 16) >> 1);
  }
  return 0xff000000 | (((rgb & 15) << 16) | ((rgb & 0xf0) << 4) | ((rgb >> 8) & 15)) * 17;
}

void Vidc::draw(unsigned end, Memc& memory, std::span<const std::uint8_t> ram) {
  if (line_ <= timing(VerticalBorder) || line_ > timing(VerticalBorderEnd)) {
    return;
  }
  const auto begin = std::max(column_, 2 * timing(HorizontalBorder) + 1);
  end = std::min(end, 2 * timing(HorizontalBorderEnd) + 1);
  if (begin >= end) {
    return;
  }
  auto* row = pixels_.data() + line_ * kPitch;
  const auto border = colour(Border / 4, false);
  if (flyback() || !memory.video_enabled()) {
    std::fill(row + begin, row + end, border);
    return;
  }
  const auto bits = depth();
  // Figures 13-16. The display shifter delays the pixel stream by 19, 11, 7 or 5 pixels.
  const auto delay = 3 + 16 / bits;
  const auto start = 2 * timing(HorizontalDisplay) + delay;
  const auto stop = 2 * timing(HorizontalEnd) + delay;
  const auto pointer = (registers_[HorizontalCursor / 4] >> 13) + 6;
  const auto cursor_line = line_ - timing(VerticalCursor) - 1;
  const bool visible = line_ > timing(VerticalCursor) && line_ <= timing(VerticalCursorEnd);
  // The colours of the shallower depths, looked up once.
  std::array<unsigned, 16> colours{};
  if (bits != 8 && end - begin > 16) {
    for (unsigned index = 0; index < 1u << bits; ++index) {
      colours[index] = colour(index, false);
    }
  }
  const bool looked_up = bits != 8 && end - begin > 16;
  auto data = data_;
  auto remaining = remaining_;
  for (auto x = begin; x < end; ++x) {
    auto pixel = border;
    if (x >= start && x < stop) {
      if (remaining == 0) {
        data = memory.video_dma();
        remaining = 16;
      }
      const auto shift = ((x - start) * bits) & 7;
      const auto index = (ram[data] >> shift) & ((1u << bits) - 1);
      pixel = looked_up ? colours[index] : colour(index, bits == 8);
      if (shift + bits == 8) {
        ++data;
        --remaining;
      }
    }
    if (visible && x >= pointer && x < pointer + 32) {
      // Two 32-pixel rows per 16-byte cursor burst. Colour zero is transparent.
      if (x == pointer && (cursor_line & 1) == 0) {
        cursor_ = memory.cursor_dma();
      }
      const auto offset = (cursor_line & 1) * 8 + (x - pointer) / 4;
      const auto ink = (ram[cursor_ + offset] >> (2 * ((x - pointer) & 3))) & 3;
      if (ink != 0) {
        pixel = colour(Border / 4 + ink, false);
      }
    }
    row[x] = pixel;
  }
  data_ = data;
  remaining_ = remaining;
}

int Vidc::amplitude(unsigned sample) {
  // Figures 42-43. Each successive chord doubles the step size.
  const int point = static_cast<int>((sample >> 1) & 15);
  const int level = ((16 + point) << ((sample >> 5) & 7)) - 16;
  return (sample & 1) != 0 ? -level : level;
}

void Vidc::sample(Memc& memory, std::span<const std::uint8_t> ram) {
  int left = 0;
  int right = 0;
  if (memory.sound_enabled()) {
    if (sample_index_ == 16) {
      sound_ = memory.sound_dma();
      sample_index_ = 0;
    }
    // Table 2. The register at &60 is channel 7. Integrate the 6 active
    // stereo time slots of each sample, with the first quarter muted.
    const auto channel = (sample_index_ + 1) & 7;
    const auto image = static_cast<int>(registers_[Stereo7 / 4 + channel] & 7);
    const int level = amplitude(ram[sound_ + sample_index_]);
    ++sample_index_;
    const int balance = image == 0 ? 3 : image - 1;
    left = level * (6 - balance);
    right = level * balance;
  } else {
    sample_index_ = 16;
  }
  synth_.add_delta(audio_time_ - sample_phase_, left - left_, right - right_);
  left_ = left;
  right_ = right;
}

void Vidc::advance(unsigned clocks, Memc& memory, std::span<const std::uint8_t> ram) {
  const auto frequency = registers_[SoundFrequency / 4];
  audio_time_ += clocks;
  if ((frequency & 0x100) != 0) {
    const auto interval = 8 * ((frequency & 255) + 1); // SFR period in microseconds, figure 26
    sample_phase_ += clocks;
    while (sample_phase_ >= interval) {
      sample_phase_ -= interval;
      sample(memory, ram);
    }
  }
  phase_ += clocks * rate();
  auto count = phase_ / 8;
  phase_ %= 8;
  while (count != 0) {
    if (column_ >= width()) {
      column_ = 0;
    }
    const auto amount = std::min(count, width() - column_);
    draw(column_ + amount, memory, ram);
    column_ += amount;
    count -= amount;
    if (column_ == width()) {
      column_ = 0;
      ++line_;
      if (line_ >= height()) {
        line_ = 0;
        ++frames_;
      }
      if (line_ == timing(VerticalDisplay) + 1) {
        memory.begin_display();
        remaining_ = 0;
      }
    }
  }
}

emu::VideoView Vidc::video() const {
  const auto x = 2 * timing(HorizontalBorder) + 1;
  const auto y = timing(VerticalBorder) + 1;
  const auto end_x = 2 * timing(HorizontalBorderEnd) + 1;
  const auto end_y = timing(VerticalBorderEnd) + 1;
  if (end_x <= x || end_y <= y) {
    return {pixels_.data(), 640, 256, kPitch, kTubeWidth, kTubeHeight};
  }
  const auto visible_width = static_cast<int>(end_x - x);
  const auto visible_height = static_cast<int>(end_y - y);
  // Every mode fills the same 4:3 tube, as the multiscan sizes each mode to its screen: the display size does not
  // follow the mode's lines, so the picture keeps its place and scale (integer scaling's too) across a mode change.
  return {pixels_.data() + y * kPitch + x, visible_width, visible_height, kPitch, kTubeWidth, kTubeHeight};
}

emu::VideoView Vidc::blank_video() const {
  static const std::vector<std::uint32_t> kBlack(640 * 512, 0xff000000);
  return {kBlack.data(), 640, 512, 640, kTubeWidth, kTubeHeight};
}

emu::AudioView Vidc::end_audio() {
  const auto samples = synth_.end_frame(audio_time_);
  audio_time_ = 0;
  return {samples};
}

void Vidc::sync_state(emu::StateArchive& archive) {
  archive.sync_array("Registers", std::span(registers_));
  archive.sync_array("Pixels", std::span(pixels_));
  archive.sync("Line", line_);
  archive.sync("Column", column_);
  archive.sync("Phase", phase_);
  archive.sync("Frames", frames_);
  archive.sync("Data", data_);
  archive.sync("Remaining", remaining_);
  archive.sync("Cursor", cursor_);
  archive.sync("AudioTime", audio_time_);
  archive.sync("SamplePhase", sample_phase_);
  archive.sync("SampleIndex", sample_index_);
  archive.sync("Sound", sound_);
  archive.sync("Left", left_);
  archive.sync("Right", right_);
  synth_.sync_state(archive);
}

} // namespace vitrine::cores::archimedes

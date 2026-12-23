// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/riscpc/vidc20.h"

#include <algorithm>

namespace vitrine::cores::riscpc {
namespace {

constexpr std::uint32_t kBlack = 0xFF000000;
constexpr std::int64_t kAudioClock = 24'000'000; // what the synthesiser counts in
constexpr std::int64_t kTicksPerAudioClock = kTicksPerSecond / kAudioClock;

// What the chip adds to each timing register (data sheet 4.1.7 to 4.1.22).
constexpr std::array<int, 16> kAdded = {8, 8, 12, 18, 18, 12, 17, 0, 2, 1, 1, 1, 1, 1, 1, 1};

constexpr std::uint32_t screen_colour(std::uint32_t value) {
  return kBlack | (value & 0xFF) << 16 | (value & 0xFF00) | (value >> 16 & 0xFF);
}

} // namespace

Vidc20::Vidc20(int reference)
    : reference_(reference), pixels_(static_cast<std::size_t>(kPitch) * kRows, kBlack) {
  // A quiet raster until the program sets one: 15.6 kHz and 50 Hz.
  timing_ = {1536, 100, 200, 260, 1540, 1540, 0, 0, 312, 3, 20, 30, 300, 305, 0, 0};
  timing_[kHorizontalEnd] = 1500;
  timing_[kHorizontalBorderEnd] = 1530;
  palette_.fill(kBlack);
  cursor_palette_.fill(kBlack);
  control_ = 2;
  synth_.set_rates(static_cast<double>(kAudioClock), emu::kAudioSampleRate);
}

void Vidc20::write(std::uint32_t value) {
  switch (value >> 28) {
  case 0x0:
    palette_[palette_index_] = screen_colour(value);
    ++palette_index_;
    break;
  case 0x1:
    palette_index_ = static_cast<std::uint8_t>(value);
    break;
  case 0x4:
  case 0x5:
  case 0x6:
  case 0x7:
    cursor_palette_[value >> 28 & 3] = screen_colour(value);
    break;
  case 0x8:
  case 0x9: {
    const unsigned index = (value >> 24 & 7) | (value >> 25 & 8);
    if ((value & 0x08000000) == 0) {
      // The pointer's own two highest bits are for a dual LCD panel.
      timing_[index] = static_cast<int>(value & (index < 8 ? 0x7FFFu : 0x1FFFu)) + kAdded[index];
    }
    break;
  }
  case 0xA:
    stereo_[value >> 24 & 7] = value & 7;
    break;
  case 0xB:
    if ((value & 0x01000000) == 0) {
      sound_frequency_ = static_cast<std::uint8_t>(value);
    } else {
      sound_control_ = value & 15;
    }
    break;
  case 0xC:
    external_ = value & 0x0FFFFFFF;
    break;
  case 0xD:
    synthesiser_ = value & 0x0FFFFFFF;
    break;
  case 0xE:
    control_ = value & 0x0FFFFFFF;
    break;
  case 0xF:
    data_control_ = value & 0x0FFFFFFF;
    break;
  default:
    break;
  }
}

// ---- Timing -----------------------------------------------------------------------------------------------------------

std::int64_t Vidc20::clock_rate() const {
  const std::int64_t multiplier = (control_ & 3) == 2 ? 1 : (synthesiser_ >> 8 & 63) + 1;
  return std::int64_t{reference_} * 1'000'000 * multiplier;
}

std::int64_t Vidc20::clock_divider() const {
  const std::int64_t divider = (control_ & 3) == 2 ? 1 : (synthesiser_ & 63) + 1;
  return divider * ((control_ >> 2 & 7) + 1);
}

std::int64_t Vidc20::take_line_time() {
  const std::int64_t rate = clock_rate();
  // The remainder is of the rate that there was; a change of mode loses a tick at the most.
  const std::int64_t total = std::int64_t{width()} * clock_divider() * kTicksPerSecond + line_remainder_ % rate;
  line_remainder_ = total % rate;
  // The shortest line there is, for a program that is still setting its registers.
  return std::max(total / rate, 4 * kTicksPerMicrosecond);
}

std::int64_t Vidc20::line_centihz() const { return clock_rate() * 100 / (std::int64_t{width()} * clock_divider()); }

std::int64_t Vidc20::frame_ns() const { return frame_numerator() * 1000 / (clock_rate() / 1'000'000); }

bool Vidc20::flyback() const { return !in_display(); }

int Vidc20::line_share() const {
  if (!in_display()) {
    return 0;
  }
  return std::clamp((timing_[kHorizontalEnd] - timing_[kHorizontalDisplay]) * 256 / width(), 0, 256);
}

bool Vidc20::next_line() {
  ++line_;
  if (line_ >= lines()) {
    line_ = 0;
    return true;
  }
  return false;
}

// ---- Drawing ----------------------------------------------------------------------------------------------------------

int Vidc20::bits_per_pixel() const {
  constexpr std::array<int, 8> kDepths = {1, 2, 4, 8, 16, 32, 32, 32};
  return kDepths[control_ >> 5 & 7];
}

int Vidc20::line_bytes() const {
  if (!in_display()) {
    return 0;
  }
  const int pixels = std::clamp(timing_[kHorizontalEnd] - timing_[kHorizontalDisplay], 0, kPitch);
  return pixels * bits_per_pixel() / 8;
}

bool Vidc20::wants_cursor() const {
  return line_ >= timing_[kVerticalCursor] && line_ < timing_[kVerticalCursorEnd] &&
         ((line_ - timing_[kVerticalCursor]) & 1) == 0;
}

void Vidc20::draw_pixels(std::uint32_t* row, int from, int to, std::span<const std::uint8_t> data) const {
  const int bits = bits_per_pixel();
  const std::uint8_t* at = data.data();
  const int count = std::min(to - from, static_cast<int>(data.size()) * 8 / bits);
  std::uint32_t* out = row + from;
  switch (bits) {
  case 8:
    for (int i = 0; i < count; ++i) {
      out[i] = palette_[at[i]];
    }
    break;
  case 16:
    // The three tables see overlapping eight bits each (Application Note, "16 bit Colour").
    for (int i = 0; i < count; ++i) {
      const unsigned pixel = at[2 * i] | static_cast<unsigned>(at[2 * i + 1]) << 8;
      out[i] = kBlack | (palette_[pixel & 0xFF] & 0xFF0000) | (palette_[pixel >> 4 & 0xFF] & 0x00FF00) |
               (palette_[pixel >> 8] & 0x0000FF);
    }
    break;
  case 32:
    for (int i = 0; i < count; ++i) {
      out[i] = kBlack | (palette_[at[4 * i]] & 0xFF0000) | (palette_[at[4 * i + 1]] & 0x00FF00) |
               (palette_[at[4 * i + 2]] & 0x0000FF);
    }
    break;
  default: {
    const unsigned mask = (1u << bits) - 1;
    for (int i = 0; i < count; ++i) {
      const int bit = i * bits;
      out[i] = palette_[at[bit >> 3] >> (bit & 7) & mask];
    }
    break;
  }
  }
}

void Vidc20::draw_line(std::span<const std::uint8_t> data, std::span<const std::uint8_t> cursor, bool video_on) {
  const int y = line_ - timing_[kVerticalBorder];
  if (y < 0 || y >= kRows || line_ >= timing_[kVerticalBorderEnd]) {
    return;
  }
  std::uint32_t* const row = pixels_.data() + static_cast<std::size_t>(y) * kPitch;
  const int origin = timing_[kHorizontalBorder];
  const int end = std::clamp(timing_[kHorizontalBorderEnd] - origin, 0, kPitch);
  const bool shows = (external_ & 0x1000) != 0 && (control_ & 0x4000) == 0;
  std::fill(row, row + end, shows ? cursor_palette_[0] : kBlack);
  if (!shows) {
    return;
  }
  if (video_on && !data.empty()) {
    const int from = std::clamp(timing_[kHorizontalDisplay] - origin, 0, end);
    const int to = std::clamp(timing_[kHorizontalEnd] - origin, from, end);
    draw_pixels(row, from, to, data);
  }
  if (video_on && line_ >= timing_[kVerticalCursor] && line_ < timing_[kVerticalCursorEnd] &&
      cursor.size() >= kCursorBytes) {
    const std::size_t half = ((line_ - timing_[kVerticalCursor]) & 1) != 0 ? 8 : 0;
    const int left = timing_[kHorizontalCursor] - origin;
    for (int i = 0; i < 32; ++i) {
      const unsigned ink = cursor[half + static_cast<std::size_t>(i / 4)] >> (2 * (i & 3)) & 3;
      if (ink != 0 && left + i >= 0 && left + i < end) {
        row[left + i] = cursor_palette_[ink];
      }
    }
  }
}

emu::VideoView Vidc20::video() const {
  const int shown_width = std::clamp(timing_[kHorizontalBorderEnd] - timing_[kHorizontalBorder], 0, kPitch);
  const int shown_lines = std::clamp(timing_[kVerticalBorderEnd] - timing_[kVerticalBorder], 0, kRows);
  if (shown_width == 0 || shown_lines == 0) {
    return blank_video();
  }
  // Every mode fills the monitor's tube.
  return {pixels_.data(), shown_width, shown_lines, kPitch, kTubeWidth, kTubeHeight};
}

emu::VideoView Vidc20::blank_video() const {
  static const std::vector<std::uint32_t> kNothing(static_cast<std::size_t>(640) * 480, kBlack);
  return {kNothing.data(), 640, 480, 640, kTubeWidth, kTubeHeight};
}

// ---- Sound ------------------------------------------------------------------------------------------------------------

int Vidc20::amplitude(unsigned sample) {
  // Eight chords, each with twice the steps of the one before, and the sign in bit 0.
  const int point = static_cast<int>(sample >> 1 & 15);
  const int level = ((16 + point) << (sample >> 5 & 7)) - 16;
  return (sample & 1) != 0 ? -level : level;
}

void Vidc20::set_level(std::int64_t time, int left, int right) {
  if (left != left_ || right != right_) {
    const std::int64_t at = std::max<std::int64_t>(time - audio_start_, 0) / kTicksPerAudioClock;
    synth_.add_delta(static_cast<std::uint32_t>(at), left - left_, right - right_);
    left_ = left;
    right_ = right;
  }
}

void Vidc20::set_line_in(std::int64_t time, int left, int right) {
  if (left != line_in_[0] || right != line_in_[1]) {
    const std::int64_t at = std::max<std::int64_t>(time - audio_start_, 0) / kTicksPerAudioClock;
    synth_.add_delta(static_cast<std::uint32_t>(at), left - line_in_[0], right - line_in_[1]);
    line_in_ = {left, right};
  }
}

std::int64_t Vidc20::sound_event() const {
  const std::int64_t left = std::max(queued_ - played_, 0);
  const std::int64_t units = std::int64_t{sound_frequency_} + 2;
  return sound_time_ + (serial_sound() ? left / 4 * 64 * units * kTicksPerSecond / sound_clock()
                                       : left * units * kTicksPerMicrosecond);
}

bool Vidc20::play_sound(std::int64_t time) {
  while (sound_time_ <= time) {
    if (played_ >= queued_) {
      return true;
    }
    if (serial_sound()) {
      // The word's high half goes out first, to the left.
      const auto half = [&](int at) {
        const auto index = static_cast<std::size_t>((played_ & ~3) + at);
        return static_cast<int>(static_cast<std::int16_t>(queue_[index] | queue_[index + 1] << 8));
      };
      set_level(sound_time_, half(2) * 3 / 4, half(0) * 3 / 4);
      played_ += 4;
      // 64 bits' time to a pair, from the reference or from the 11.2896 MHz crystal of the sound's own clock.
      const std::int64_t clock = sound_clock();
      const std::int64_t total = 64 * (std::int64_t{sound_frequency_} + 2) * kTicksPerSecond + sound_remainder_ % clock;
      sound_time_ += total / clock;
      sound_remainder_ = total % clock;
    } else {
      // Eight channels take turns; the first quarter of each is silent, and a stereo image is a share of the rest.
      if (analog_sound()) {
        const int image = stereo_[static_cast<std::size_t>(played_ & 7)];
        const int balance = image == 0 ? 3 : image - 1;
        const int level = amplitude(queue_[static_cast<std::size_t>(played_)]);
        set_level(sound_time_, level * (6 - balance), level * balance);
      } else {
        set_level(sound_time_, 0, 0);
      }
      ++played_;
      sound_time_ += (std::int64_t{sound_frequency_} + 2) * kTicksPerMicrosecond;
    }
  }
  return false;
}

void Vidc20::fill_sound(std::span<const std::uint8_t> bytes) {
  played_ = 0;
  queued_ = static_cast<int>(std::min<std::size_t>(bytes.size(), queue_.size()));
  std::copy_n(bytes.begin(), queued_, queue_.begin());
  if (queued_ == 0) {
    set_level(sound_time_, 0, 0);
    sound_time_ += 100 * kTicksPerMicrosecond; // asked again soon
  }
}

emu::AudioView Vidc20::end_audio(std::int64_t time) {
  const std::int64_t clocks = (time - audio_start_) / kTicksPerAudioClock;
  audio_start_ += clocks * kTicksPerAudioClock;
  return {synth_.end_frame(static_cast<std::uint32_t>(clocks))};
}

void Vidc20::sync_state(emu::StateArchive& archive) {
  archive.section("VIDC20", 1, [&] {
    archive.sync_array("Timing", std::span(timing_));
    archive.sync_array("Palette", std::span(palette_));
    archive.sync_array("CursorPalette", std::span(cursor_palette_));
    archive.sync("PaletteIndex", palette_index_);
    archive.sync("Control", control_);
    archive.sync("External", external_);
    archive.sync("Synthesiser", synthesiser_);
    archive.sync("DataControl", data_control_);
    archive.sync("Line", line_);
    archive.sync("LineRemainder", line_remainder_);
    archive.sync_array("Stereo", std::span(stereo_));
    archive.sync("SoundFrequency", sound_frequency_);
    archive.sync("SoundControl", sound_control_);
    archive.sync_array("Queue", std::span(queue_));
    archive.sync("Queued", queued_);
    archive.sync("Played", played_);
    archive.sync("SoundTime", sound_time_);
    archive.sync("SoundRemainder", sound_remainder_);
    archive.sync("AudioStart", audio_start_);
    archive.sync("Left", left_);
    archive.sync("Right", right_);
    archive.sync_array("LineIn", std::span(line_in_));
    synth_.sync_state(archive);
  });
}

} // namespace vitrine::cores::riscpc

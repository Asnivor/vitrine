// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::emu {

// Every core produces interleaved stereo s16 at this rate (decision D1). Cores synthesise straight
// to it (blip_buf resamples from the machine clock), so nothing downstream resamples core audio.
inline constexpr std::uint32_t kAudioSampleRate = 48000;
inline constexpr int kAudioChannels = 2;

struct RunFlags {
  bool render_video = true;
  bool render_audio = true;
};

struct FrameResult {
  bool lagged = false;          // the machine did not poll input this frame
  std::uint64_t cycles = 0;     // machine cycles executed this frame
};

// Part of every core's state (see docs/development.md determinism rules).
struct FrameCounters {
  std::uint64_t frame = 0;
  std::uint64_t lag_count = 0;
  bool is_lag = false;
};

// A view of the core's framebuffer, valid until the next run_frame().
// Pixels are 0xAARRGGBB with alpha always 0xFF; rows are `pitch` pixels apart.
// width/height are the buffer's real pixel dimensions; virtual_width/height are the
// aspect-correct display size (e.g. a CPC mode 2 640x200 buffer displays as 640x480).
struct VideoView {
  const std::uint32_t* pixels = nullptr;
  int width = 0;
  int height = 0;
  int pitch = 0;
  int virtual_width = 0;
  int virtual_height = 0;
  int rows_per_line = 1; // buffer rows a scanline takes (the CPC's monitor draws two, for interlace)
  // The part of the buffer the machine is displaying in, inside its borders, when the user wants those cropped (a core
  // setting; host::PictureCrop does it). Empty: show all of it.
  struct Area {
    int x = 0, y = 0, w = 0, h = 0;
    friend constexpr bool operator==(const Area&, const Area&) = default;
  };
  Area used{};
  // Where `used` leaves out what only a television's frame hid: the part to show without such a frame, which loses
  // nothing but black. Empty: `used`. The same as `used`: the part has another shape than the picture, and is shown as
  // it is in a frame too. A recording then keeps the picture's shape, unless the part is `fixed`: the same all the
  // time.
  Area unframed{};
  bool fixed = false;
  // The picture is drawn of lines and not of dots, so that it may have any size: whole multiples of it are no better.
  bool smooth = false;

  [[nodiscard]] std::span<const std::uint32_t> row(int y) const {
    return {pixels + static_cast<std::ptrdiff_t>(y) * pitch, static_cast<std::size_t>(width)};
  }
};

// This frame's audio: interleaved stereo s16 at kAudioSampleRate. Valid until the next run_frame().
struct AudioView {
  std::span<const std::int16_t> samples;

  [[nodiscard]] std::size_t frames() const { return samples.size() / kAudioChannels; }
};

// The dots of a liquid crystal panel, as gaps between them show them.
enum class LcdDots : std::uint8_t {
  None,  // no such panel, or the picture's pixels are smaller than its dots
  Light, // dark dots on a light ground, which shows between them
  Dark,  // colour dots with black between them
};

} // namespace vitrine::emu

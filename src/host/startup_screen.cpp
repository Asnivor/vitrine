// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/startup_screen.h"

#include "host/session.h"
#include "host/state/codec.h"

#include <algorithm>
#include <chrono>
#include <utility>

namespace vitrine::host {

namespace {

constexpr std::uint32_t kRgb = 0x00FF'FFFF;

// A copy of the picture, to compare the next ones with.
struct Picture {
  std::vector<std::uint32_t> pixels;
  int width = 0;
  int height = 0;

  void take(const emu::VideoView& video) {
    width = video.width;
    height = video.height;
    pixels.clear();
    pixels.reserve(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
    for (int y = 0; y < height; ++y) {
      const auto* row = video.pixels + static_cast<std::ptrdiff_t>(y) * video.pitch;
      pixels.insert(pixels.end(), row, row + width);
    }
  }

  // The same but for a cursor: at most one pixel in 200 differs.
  [[nodiscard]] bool same(const emu::VideoView& video) const {
    if (video.width != width || video.height != height) {
      return false;
    }
    std::size_t different = 0;
    for (int y = 0; y < height; ++y) {
      const auto* row = video.pixels + static_cast<std::ptrdiff_t>(y) * video.pitch;
      const auto* mine = pixels.data() + static_cast<std::ptrdiff_t>(y) * width;
      for (int x = 0; x < width; ++x) {
        different += ((row[x] ^ mine[x]) & kRgb) != 0 ? 1 : 0;
      }
    }
    return different * 200 <= pixels.size();
  }

  [[nodiscard]] emu::VideoView view() const {
    emu::VideoView v;
    v.pixels = pixels.data();
    v.width = width;
    v.height = height;
    v.pitch = width;
    return v;
  }
};

} // namespace

bool has_detail(const emu::VideoView& video) {
  if (video.pixels == nullptr || video.width <= 0 || video.height <= 0) {
    return false;
  }
  // the same few rows from top to bottom: a grey made of dots (a Macintosh's empty screen)
  constexpr int kPatternRows = 4;
  for (int period = 2; period <= kPatternRows; ++period) {
    bool repeats = true;
    for (int y = period; y < video.height && repeats; ++y) {
      const auto* row = video.pixels + static_cast<std::ptrdiff_t>(y) * video.pitch;
      const auto* before = row - static_cast<std::ptrdiff_t>(period) * video.pitch;
      repeats = std::equal(row, row + video.width, before, [](auto a, auto b) { return ((a ^ b) & kRgb) == 0; });
    }
    if (repeats) {
      return false;
    }
  }
  // rows unlike the one above: a border round an empty screen makes two, a line of text several
  int changes = 0;
  for (int y = 1; y < video.height; ++y) {
    const auto* row = video.pixels + static_cast<std::ptrdiff_t>(y) * video.pitch;
    const auto* above = row - video.pitch;
    if (!std::equal(row, row + video.width, above, [](auto a, auto b) { return ((a ^ b) & kRgb) == 0; }) &&
        ++changes > 3) {
      return true;
    }
  }
  return false;
}

StartupScreen capture_startup_screen(const emu::CoreFactory& factory, const emu::SettingsValues& sync,
                                     emu::FirmwareProvider firmware, const StartupScreenLimits& limits,
                                     const std::atomic<bool>* cancel) {
  using Clock = std::chrono::steady_clock;
  const auto stop = Clock::now() + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(limits.seconds));
  SessionOptions options;
  options.firmware = std::move(firmware);
  const emu::StartupHint hint = factory.startup_hint(sync);
  emu::SettingsValues quick = sync;
  for (const auto& [name, value] : hint.sync) {
    quick.set(name, value);
  }
  Session session(factory, quick, emu::SettingsValues(factory.settings_schema()), std::move(options));
  const auto input = session.make_input();

  StartupScreen screen;
  Picture steady;
  bool any = false;
  std::uint64_t since = 0;
  for (std::uint64_t frame = 1; frame <= limits.frames; ++frame) {
    if (cancel != nullptr && cancel->load(std::memory_order_relaxed)) {
      screen.result = StartupScreen::Result::Cancelled;
      return screen;
    }
    session.run_frame(input);
    const auto video = session.core().video();
    if (frame < hint.frames || !has_detail(video)) {
      since = 0;
    } else if (since == 0 || !steady.same(video)) {
      steady.take(video);
      screen.shown_width = video.virtual_width > 0 ? video.virtual_width : video.width;
      screen.shown_height = video.virtual_height > 0 ? video.virtual_height : video.height;
      any = true;
      since = 1;
      screen.frame = frame;
    } else if (++since >= limits.steady) {
      steady.take(video);  // as it is now: text may have gone on appearing a letter at a time
      screen.frame = frame;
      break;
    }
    if (limits.seconds > 0 && Clock::now() >= stop) {
      break;
    }
  }
  if (any) {
    screen.result = StartupScreen::Result::Shown;
    screen.png = encode_png(steady.view());
  }
  return screen;
}

} // namespace vitrine::host

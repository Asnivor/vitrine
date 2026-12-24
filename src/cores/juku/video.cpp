// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// How the timers are wired follows MAME's Juku driver (src/mame/ussr/juku.cpp, BSD-3-Clause, Dirk Best and Märt Põder).

#include "cores/juku/video.h"

#include <algorithm>
#include <climits>

namespace vitrine::cores::juku {
namespace {

// Each of the two timers: 0 the period, 1 the dark part, 2 the time in it until the monitor's pulse.
constexpr int kPeriod = 0;
constexpr int kDark = 1;
constexpr int kSyncDelay = 2;

// From the start of a pulse to what a monitor shows.
constexpr int kCharactersAfterSync = 10;
constexpr int kLinesAfterSync = 23;

constexpr int kDotsPerCharacter = 8;
constexpr int kVirtualWidth = 384; // 52 us in the square pixels of a 7.375 MHz PAL line
constexpr std::uint32_t kBlack = 0xFF000000u;
constexpr std::uint32_t kWhite = 0xFFFFFFFFu;

void trigger(devices::I8253& timer, int channel) {
  timer.gate(channel, false);
  timer.gate(channel, true);
}

// A one-shot's length, from the clock that starts it.
int start_one_shot(devices::I8253& timer, int channel) {
  trigger(timer, channel);
  timer.clock(channel);
  const int length = timer.output(channel) ? 0 : timer.clocks_to_change(channel);
  return length == INT_MAX ? 0 : length;
}

} // namespace

Video::Video()
    : framebuffer_(static_cast<std::size_t>(kVisibleCharacters) * kDotsPerCharacter * kVisibleLines, kBlack) {
  power_on();
}

void Video::power_on() {
  for (devices::I8253* timer : {&line_timer_, &frame_timer_}) {
    timer->reset();
    for (const int channel : {kPeriod, kDark, kSyncDelay}) {
      timer->gate(channel, true);
    }
  }
  address_ = 0;
  lines_after_sync_ = 0;
  drawn_.fill(0);
  shown_.fill(0);
}

void Video::run_line(std::span<const std::uint8_t> memory) {
  if (line_timer_.clock(kPeriod, kLineCharacters) == 0) {
    return; // not set up yet
  }
  const int dark = start_one_shot(line_timer_, kDark);
  const int sync_delay = start_one_shot(line_timer_, kSyncDelay);
  line_timer_.clock(kDark, kLineCharacters - 1);
  line_timer_.clock(kSyncDelay, kLineCharacters - 1);

  if (frame_timer_.clock(kPeriod) != 0) {
    trigger(frame_timer_, kDark);
    trigger(frame_timer_, kSyncDelay);
    address_ = 0;
    shown_ = drawn_;
    drawn_.fill(0);
  }
  const bool before_sync = !frame_timer_.output(kSyncDelay);
  frame_timer_.clock(kDark);
  frame_timer_.clock(kSyncDelay);
  lines_after_sync_ = before_sync && frame_timer_.output(kSyncDelay) ? 0 : lines_after_sync_ + 1;
  if (!frame_timer_.output(kDark)) {
    return;
  }
  const int row = lines_after_sync_ - kLinesAfterSync;
  const int left = dark - sync_delay - kCharactersAfterSync;
  for (int index = 0; index < kLineCharacters - dark; ++index) {
    const int column = left + index;
    if (row >= 0 && row < kVisibleLines && column >= 0 && column < kVisibleCharacters) {
      drawn_[static_cast<std::size_t>(row * kVisibleCharacters + column)] = memory[address_ % memory.size()];
    }
    ++address_;
  }
}

void Video::render() {
  std::uint32_t* out = framebuffer_.data();
  for (const std::uint8_t dots : shown_) {
    for (int bit = kDotsPerCharacter - 1; bit >= 0; --bit) {
      *out++ = ((dots >> bit) & 1) != 0 ? kWhite : kBlack;
    }
  }
}

emu::VideoView Video::view() const {
  constexpr int kWidth = kVisibleCharacters * kDotsPerCharacter;
  return {framebuffer_.data(), kWidth, kVisibleLines, kWidth, kVirtualWidth, kVisibleLines, 1};
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("juku_video", 1, [&] {
    line_timer_.sync_state(archive);
    archive.sync("address", address_);
    archive.sync("lines_after_sync", lines_after_sync_);
    archive.sync_array("drawn", std::span(drawn_));
    archive.sync_array("shown", std::span(shown_));
  });
  archive.section("juku_frame_timer", 1, [&] { frame_timer_.sync_state(archive); });
}

} // namespace vitrine::cores::juku

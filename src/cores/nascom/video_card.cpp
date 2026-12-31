// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Dirk Best
// Derived from: MAME @ db241df3f0 src/devices/bus/nasbus/avc.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/nascom/video_card.h"

#include "devices/video/crtc6845/crtc6845.inl"

#include <algorithm>
#include <array>
#include <span>

namespace vitrine::cores::nascom {
namespace {

constexpr int kDots = 8; // of a double density picture, in a character of the CRTC's
// Of the 64 bytes of a line, those that aren't blanked: 392 dots of the 512.
constexpr int kFirstByte = 2, kShownBytes = 49;

// Where the usual settings put the picture: 130 characters to a line, its sync at 110, and 77 rows of four lines and
// three more, the field sync at the 68th.
constexpr int kLineCharacters = 130, kSyncAt = 110, kSyncCharacters = 9;
constexpr int kFieldLines = 311, kFieldSyncAt = 272, kPictureLines = 256;

} // namespace

VideoCard::VideoCard()
    : listener_{this}, crtc_(devices::Crtc6845<Listener>::Type::Type2, listener_), monitor_(monitor_profile()) {
  crtc_.hard_reset();
}

devices::CrtMonitor::Profile VideoCard::monitor_profile() {
  devices::CrtMonitor::Profile::Signal signal;
  signal.pixel_hz = kCharacterHz * kDots;
  signal.line_pixels = kLineCharacters * kDots;
  signal.field_lines = kFieldLines;
  signal.sync_pixels = kSyncCharacters * kDots;
  signal.pal = true;
  signal.active_start = (kLineCharacters - kSyncAt + 2 * kFirstByte) * kDots;
  signal.active_width = kShownBytes * 2 * kDots;
  signal.active_first_line = kFieldLines - kFieldSyncAt;
  signal.active_lines = kPictureLines;
  return devices::CrtMonitor::Profile::c1084s(signal); // for its RGB sockets
}

std::uint8_t VideoCard::read(int port) {
  return port == kDataPort ? static_cast<std::uint8_t>(crtc_.read_data()) : 0xFF;
}

void VideoCard::write(int port, std::uint8_t value) {
  switch (port) {
  case kIndexPort: crtc_.write_index(value); break;
  case kDataPort: crtc_.write_data(value); break;
  default: control_ = value; break;
  }
}

std::uint8_t VideoCard::read_plane(std::uint16_t address) const {
  const std::size_t plane = (control_ & 1) != 0 ? 0 : (control_ & 2) != 0 ? 1 : 2;
  return planes_[plane][address % kPlaneSize];
}

void VideoCard::write_plane(std::uint16_t address, std::uint8_t value) {
  for (std::size_t plane = 0; plane < planes_.size(); ++plane) {
    if ((control_ >> plane & 1) != 0) {
      planes_[plane][address % kPlaneSize] = value;
    }
  }
}

void VideoCard::run(std::int64_t cycles, bool render) {
  constexpr int kCharacters = 65, kCycles = 128;
  owed_ += cycles * kCharacters;
  for (; owed_ >= kCycles; owed_ -= kCycles) {
    crtc_.clock();
    ++characters_;
    draw_character(render);
  }
}

void VideoCard::draw_character(bool render) {
  constexpr std::uint32_t kBlack = 0xFF000000u;
  const bool h_sync = crtc_.hsync(), v_sync = crtc_.vsync();
  // MA1 to MA6 are the place in the line, below the two raster lines; MA0 says which half of the byte is sent.
  const int ma = crtc_.vma();
  const int place = ma >> 1 & 0x3F;
  std::array<std::uint32_t, kDots> dots;
  if (!render || !crtc_.disptmg() || place < kFirstByte || place >= kFirstByte + kShownBytes) {
    dots.fill(kBlack);
    monitor_.video_dots(dots.data(), kDots, h_sync, v_sync, render);
    return;
  }
  const auto address = static_cast<std::size_t>((ma >> 7 << 8 | (crtc_.ra() & 3) << 6 | place) & (kPlaneSize - 1));
  const int half = ma & 1;
  const int outputs = control_ >> 4 & 7;
  std::array<int, 3> lines{};
  for (int plane = 0; plane < 3; ++plane) {
    lines[static_cast<std::size_t>(plane)] = planes_[static_cast<std::size_t>(plane)][address];
  }
  const bool dense = (control_ & kDoubleDensity) != 0;
  for (int dot = 0; dot < kDots; ++dot) {
    const int single = 7 - (half * 4 + dot / 2);
    // Red's register feeds green's in double density.
    const int red = dense ? 0 : lines[0] >> single & 1;
    const int green = dense ? lines[half != 0 ? 0 : 1] >> (7 - dot) & 1 : lines[1] >> single & 1;
    const int blue = lines[2] >> single & 1;
    dots[static_cast<std::size_t>(dot)] = kBlack | ((outputs & red) != 0 ? 0xFF0000u : 0) |
                                          ((outputs & green << 1) != 0 ? 0x00FF00u : 0) |
                                          ((outputs & blue << 2) != 0 ? 0x0000FFu : 0);
  }
  monitor_.video_dots(dots.data(), kDots, h_sync, v_sync, render);
}

void VideoCard::end_field() {
  field_ = std::max(characters_, 1);
  characters_ = 0;
  field_ended_ = true;
}

bool VideoCard::take_field() {
  if (!field_ended_) {
    return false;
  }
  field_ended_ = false;
  monitor_.end_frame();
  return true;
}

Rational VideoCard::refresh_rate() const {
  return {static_cast<std::uint64_t>(kCharacterHz), static_cast<std::uint64_t>(field_)};
}

emu::VideoView VideoCard::view() const {
  return {monitor_.picture().data(), monitor_.width(),          monitor_.height(), monitor_.width(),
          monitor_.width(),          monitor_.virtual_height(), 2};
}

void VideoCard::sync_state(emu::StateArchive& archive) {
  archive.section("nascom_avc", 1, [&] {
    archive.sync_array("red", std::span(planes_[0]));
    archive.sync_array("green", std::span(planes_[1]));
    archive.sync_array("blue", std::span(planes_[2]));
    crtc_.sync_state(archive);
    monitor_.sync_state(archive);
    archive.sync("control", control_);
    archive.sync("owed", owed_);
    archive.sync("characters", characters_);
    archive.sync("field", field_);
    archive.sync("field_ended", field_ended_);
  });
}

} // namespace vitrine::cores::nascom

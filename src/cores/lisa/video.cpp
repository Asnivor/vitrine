// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Olivier Galibert
// Derived from: MAME @ db241df3f0 src/mame/apple/lisavideo.cpp (the walk through the PROM), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/lisa/video.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores::lisa {
namespace {

// The PROM's outputs.
constexpr int kEndOfLine = 0x01;
constexpr int kNoVerticalSync = 0x02;
constexpr int kVisible = 0x04;
constexpr int kEndOfFrame = 0x08;
constexpr int kSync = 0x10;
constexpr int kNoInterrupt = 0x20;
constexpr int kSerial = 0x80;

// Its inputs above the counter: two lines of the picture's address.
constexpr int kCounterMask = 0x3f;
constexpr int kRowAddress = 0x100;
constexpr int kFrameAddress = 0x4000;
// The end of the frame waits for this line of the picture's address as well. The processor board's drawing isn't at
// hand; this is what gives the frame of Apple's Lisa Hardware Manual (September 1982, 3.5.5 and 4.5.3): 379 lines at
// 60 Hz, six of them the vertical sync and nine after it. With a shorter one LisaTest fails the processor board: it
// collects the serial number's bits over eight lines of the retrace.
constexpr int kEndAddress = 0x80;

constexpr std::size_t kLongest = 65536;
// The vertical sync starts a few states into its first line, so a line is judged from here.
constexpr int kJudged = 6;

} // namespace

Raster::Raster(std::span<const std::uint8_t> prom) {
  if (prom.size() != kPromBytes) {
    throw std::runtime_error("The Lisa's video PROM must be 256 bytes.");
  }
  int counter = 0;
  std::uint16_t address = 0;
  Line line{0, 0, -1};
  int visible = 0;
  bool picture_over = false; // from the vertical sync on: the PROM's visible bit is set again in lines after it
  for (;;) {
    const int index = counter | ((address & kRowAddress) != 0 ? 0x40 : 0) | ((address & kFrameAddress) != 0 ? 0x80 : 0);
    const int value = prom[static_cast<std::size_t>(index)];
    if ((value & kNoInterrupt) == 0 && retrace_ == 0) {
      retrace_ = states();
    }
    if ((value & kNoVerticalSync) == 0) {
      picture_over = true;
    }
    if (counter == kJudged && (value & kVisible) != 0 && !picture_over) {
      line.row = height_;
      ++height_;
    }
    states_.push_back({address, (value & kVisible) != 0, (value & kSync) != 0, (value & kSerial) != 0});
    if ((value & kVisible) != 0) {
      ++address;
      ++visible;
    }
    const bool frame_ends = (value & kEndOfFrame) != 0 && (address & kEndAddress) != 0;
    if ((value & (kEndOfLine | kEndOfFrame)) != 0) {
      line.end = states();
      lines_.push_back(line);
      width_ = std::max(width_, line.row >= 0 ? visible * kStatePixels : 0);
      line = {0, address, -1};
      visible = 0;
      counter = 0;
    } else {
      counter = (counter + 1) & kCounterMask;
    }
    if (frame_ends) {
      break;
    }
    if (states_.size() == kLongest) {
      throw std::runtime_error("The Lisa's video PROM never ends a frame.");
    }
  }
  if (retrace_ == 0 || width_ == 0) {
    throw std::runtime_error("The Lisa's video PROM shows no picture.");
  }
}

} // namespace vitrine::cores::lisa

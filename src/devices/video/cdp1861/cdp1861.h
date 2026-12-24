// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/cdp1802/cdp1802.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// What sets one member of the family apart: the lines of its frame, and when a line loses a cycle.
struct Cdp1861Timing {
  int lines;
  int display_start; // the first line it asks bytes for
  int display_end;
  bool short_unless_execute; // a line is a cycle short unless the CPU is in S1 at its start; else only if it is in S0
};

// The CDP1861 "Pixie": 262 lines of NTSC, 128 of them displayed.
inline constexpr Cdp1861Timing kCdp1861Timing = {262, 80, 208, true};
// The CDP1864: 312 lines of PAL, 192 displayed.
inline constexpr Cdp1861Timing kCdp1864Timing = {312, 76, 268, false};

// The video chips that make a picture out of the CDP1802's DMA cycles. The chip counts machine cycles, 14 to a line and
// eight dots to a cycle, and owns no memory: in each displayed line it asks for eight bytes of DMA, and shows each as
// it goes by. Two lines before the display it raises an interrupt, in which the program points R(0) at the picture; EFX
// marks the last four lines before the display and its own last four.
//
// Where the CPU is at a line's start decides that line's length: out of step, it is one cycle short, so the CPU's
// cycles and the chip's fall together again after a line or two.
//
// The machine calls machine_cycle() at the start of each cycle of the CPU, then dma() for a byte of DMA out. Colours
// are the machine's: the CDP1861 has black and white, and the colour parts beside it (CDP1862) or in it (CDP1864) say
// what a lit dot and the background are. The background fills the line from edge to edge while the display is on.
//
// Source: RCA's CDP1861 and CDP1864 datasheets; the CDP1861's lines and the short lines as MAME's
// cdp1861.cpp and cdp1864.cpp have them, the CDP1864's lines as Emma 02's machine files give them. See the README.
class Cdp1861 {
public:
  static constexpr int kCyclesPerLine = 14;
  static constexpr int kDotsPerCycle = 8;
  static constexpr int kLineDots = kCyclesPerLine * kDotsPerCycle;
  // Colours: red, green and blue are bits 2 to 0, and bit 3 makes it one of the darker background's.
  static constexpr std::uint8_t kBlack = 0;
  static constexpr std::uint8_t kWhite = 7;
  static constexpr std::uint8_t kDark = 8;
  [[nodiscard]] static constexpr std::uint32_t rgb(std::uint8_t colour) {
    const std::uint32_t level = (colour & kDark) != 0 ? 0x80u : 0xFFu;
    return 0xFF000000u | ((colour & 4) != 0 ? level << 16 : 0) | ((colour & 2) != 0 ? level << 8 : 0) |
           ((colour & 1) != 0 ? level : 0);
  }

  explicit Cdp1861(const Cdp1861Timing& timing)
      : timing_(timing), pixels_(static_cast<std::size_t>(timing.lines) * kLineDots, kBlack) {}

  void reset() {
    line_ = 0;
    cycle_ = 0;
    next_line_ = 0;
    next_cycle_ = 0;
    display_ = false;
    dma_ = false;
    interrupt_ = false;
    efx_ = false;
  }

  void display_on() { display_ = true; }
  void display_off() {
    display_ = false;
    dma_ = false;
    interrupt_ = false;
  }
  [[nodiscard]] bool display() const { return display_; }
  void set_background(std::uint8_t colour) { background_ = colour; }

  [[nodiscard]] bool dma_request() const { return dma_; }
  [[nodiscard]] bool interrupt_request() const { return interrupt_; }
  [[nodiscard]] bool efx() const { return efx_; }
  [[nodiscard]] int line() const { return line_; }

  // The start of a machine cycle. True when it is the first of a frame.
  bool machine_cycle(Cdp1802State state) {
    line_ = next_line_;
    cycle_ = next_cycle_;
    if (cycle_ == 0) {
      start_line();
    }
    if (line_ >= timing_.display_start && line_ < timing_.display_end) {
      if (cycle_ == kDmaStart && display_) {
        dma_ = true;
      } else if (cycle_ == kDmaEnd) {
        dma_ = false;
      }
    }
    fill(cycle_);

    ++next_cycle_;
    const bool in_step = timing_.short_unless_execute ? state == Cdp1802State::Execute : state != Cdp1802State::Fetch;
    if (cycle_ == 0 && !in_step) {
      fill(next_cycle_);
      ++next_cycle_;
    }
    if (next_cycle_ >= kCyclesPerLine) {
      next_cycle_ = 0;
      next_line_ = (line_ + 1) % timing_.lines;
    }
    return cycle_ == 0 && line_ == 0;
  }

  // The byte of a DMA cycle, the highest bit first.
  void dma(std::uint8_t value, std::uint8_t colour = kWhite) {
    std::uint8_t* dots = cell(cycle_);
    const int count = std::min(kDotsPerCycle, kLineDots - first_dot(cycle_));
    for (int dot = 0; dot < count; ++dot) {
      if (((value << dot) & 0x80) != 0) {
        dots[dot] = colour;
      }
    }
  }

  // The whole raster in colours, blanking included: kLineDots x the timing's lines.
  [[nodiscard]] const std::uint8_t* pixels() const { return pixels_.data(); }

  void sync_state(emu::StateArchive& archive) {
    archive.section("CDP1861", 1, [&] {
      archive.sync("line", line_);
      archive.sync("cycle", cycle_);
      archive.sync("next_line", next_line_);
      archive.sync("next_cycle", next_cycle_);
      archive.sync("display", display_);
      archive.sync("dma", dma_);
      archive.sync("interrupt", interrupt_);
      archive.sync("efx", efx_);
      archive.sync("background", background_);
      archive.sync_array("pixels", std::span(pixels_)); // the lines of this frame already drawn
    });
  }

private:
  static constexpr int kDmaStart = 2;
  static constexpr int kDmaEnd = 10;
  static constexpr int kInterruptLines = 2; // before the display
  static constexpr int kEfxLines = 4;
  static constexpr int kShiftDelay = 4; // dots from a DMA cycle's start to its byte's first

  static constexpr int first_dot(int cycle) { return cycle * kDotsPerCycle + kShiftDelay; }
  [[nodiscard]] std::uint8_t* cell(int cycle) {
    return pixels_.data() + static_cast<std::ptrdiff_t>(line_) * kLineDots + first_dot(cycle);
  }
  void fill(int cycle) {
    const int count = std::min(kDotsPerCycle, kLineDots - first_dot(cycle));
    std::fill_n(cell(cycle), count, display_ ? background_ : kBlack);
  }

  void start_line() {
    const int start = timing_.display_start;
    const int end = timing_.display_end;
    efx_ = (line_ >= start - kEfxLines && line_ < start) || (line_ >= end - kEfxLines && line_ < end);
    if (line_ == start - kInterruptLines && display_) {
      interrupt_ = true;
    } else if (line_ == start) {
      interrupt_ = false;
    }
  }

  const Cdp1861Timing timing_;
  std::vector<std::uint8_t> pixels_;
  std::uint8_t background_ = kBlack;
  int line_ = 0;
  int cycle_ = 0;
  int next_line_ = 0;
  int next_cycle_ = 0;
  bool display_ = false;
  bool dma_ = false;
  bool interrupt_ = false;
  bool efx_ = false;
};

} // namespace vitrine::devices

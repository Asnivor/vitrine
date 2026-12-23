// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// The 1801VP1-037 (К1801ВП1-037), the video and memory controller of the Elektronika BK: it reads 32 words of screen
// memory for each of 256 lines, puts the picture's first line where the scroll register says, refreshes the dynamic
// memory and lets the processor into it once in every eight of its clocks.
//
// The counters and the memory cycle follow the reverse-engineered model of the chip in github.com/1801BM1/k1801 (folder
// 037, CC-BY 3.0), read for facts. All clocks here are the chip's own, of 6 MHz: a dot of the 512 is half of one.
class K1801Vp037 {
public:
  static constexpr int kClockHz = 6'000'000;
  static constexpr int kWordClocks = 8;
  static constexpr int kWordsPerLine = 32;
  static constexpr int kBlankClocks = 128; // of each line, before the picture
  static constexpr int kLineClocks = kBlankClocks + kWordsPerLine * kWordClocks;
  static constexpr int kBlankLines = 64; // of each frame, before the picture
  static constexpr int kPictureLines = 256;
  static constexpr int kLines = kBlankLines + kPictureLines;
  static constexpr int kFrameClocks = kLines * kLineClocks;
  static constexpr int kSyncLine = 21; // the frame synchronisation's first line of three

  static constexpr std::uint16_t kScrollBits = 0x00FF;
  static constexpr std::uint16_t kFullScreen = 0x0200; // clear: only the top quarter is shown

  // One word of the picture.
  struct Word {
    int line = 0;
    int column = 0;            // 0 to 31
    std::uint16_t address = 0; // in the 16K of screen memory
    bool shown = false;
  };

  void power_on();
  void begin_frame();

  // 177664.
  [[nodiscard]] std::uint16_t scroll() const { return scroll_; }
  // Bring the picture up to date first.
  void write_scroll(std::uint16_t value) { scroll_ = value & (kScrollBits | kFullScreen); }

  // Gives `draw` every word that is read before `clock` of the frame.
  template <class Draw>
  void run_to(int clock, Draw&& draw) {
    if (!scroll_loaded_ && clock >= kScrollLine * kLineClocks) {
      scroll_loaded_ = true;
      first_line_ = static_cast<std::uint8_t>((scroll_ & kScrollBits) + kLinesAfterScroll);
    }
    while (next_word_ < kPictureLines * kWordsPerLine) {
      const int line = next_word_ / kWordsPerLine;
      const int column = next_word_ % kWordsPerLine;
      if ((kBlankLines + line) * kLineClocks + kBlankClocks + column * kWordClocks + kFetchClock >= clock) {
        return;
      }
      const int row = (first_line_ + line) & 0xFF;
      draw(Word{line, column, static_cast<std::uint16_t>(row * kWordsPerLine * 2 + column * 2),
                line < kQuarterLines || (scroll_ & kFullScreen) != 0});
      ++next_word_;
    }
  }

  // When the memory answers a processor whose DIN or DOUT falls at `strobe`; both in halves of the processor's clock.
  // The processor sees the answer at the falling edge after it. Its turn comes at one fixed clock of the eight, at the
  // same point of the frame each time.
  [[nodiscard]] static std::int64_t reply_at_3_mhz(std::int64_t strobe);
  [[nodiscard]] static std::int64_t reply_at_4_mhz(std::int64_t strobe);
  // The chip's clock at a time in halves of the processor's.
  [[nodiscard]] static std::int64_t clock_at_3_mhz(std::int64_t half);
  [[nodiscard]] static std::int64_t clock_at_4_mhz(std::int64_t half);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kFetchClock = 3;  // of the word's eight
  static constexpr int kScrollLine = 24; // the line counter is held at the scroll register until here
  static constexpr int kLinesAfterScroll = kBlankLines - kScrollLine;
  static constexpr int kQuarterLines = 64;

  std::uint16_t scroll_ = 0;
  std::uint8_t first_line_ = 0;
  bool scroll_loaded_ = false;
  int next_word_ = 0;
};

} // namespace vitrine::devices

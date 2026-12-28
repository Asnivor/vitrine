// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// Derived from: Hatari @ 7deb4ff4c4 src/falcon/videl.c
//   Videl emulation, (C) 2001-2008 ARAnyM developer team, (C) Hatari developers
//   (GPL-2.0-or-later; see licenses/Hatari-GPL-2.0-or-later.txt)

#pragma once

#include "cores/atari030/tt_video.h"
#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::falcon030 {

// What is plugged into the video port, as FF8006 reports it.
enum class Monitor : std::uint8_t { kMono, kRgb, kVga, kTelevision };

// The Videl: a video chip whose every edge is a register. Its counters give the line, the field, the borders and the
// display; the pixels are 1, 2, 4 or 8 bitplanes through a palette of 262,144 colours, or sixteen-bit true colour, and
// a write to the ST's mode register makes it an ST or STE shifter. A line is drawn as its display ends.
//
// The picture is laid out as a monitor would: an RGB monitor or a TV by the time since the sync pulses, so that
// overscan spreads into the borders, and a VGA or monochrome one with the display in the middle.
class Videl {
public:
  static constexpr int kMaxWidth = 896;
  static constexpr int kMaxHeight = 640;

  explicit Videl(Monitor monitor);
  void reset(std::int64_t now);

  [[nodiscard]] std::int64_t next_event() const { return next_; }
  // Does what is due at next_event().
  atari030::BeamEvents step(std::span<const std::uint8_t> ram);
  [[nodiscard]] bool display() const { return display_; }
  // The longwords of the line just read from memory, once: the processor waits for them.
  [[nodiscard]] int take_fetched();

  // FF8200 to FF82FF, and the palette at FF9800 to FF9BFF, by their offsets.
  [[nodiscard]] std::uint8_t read(int offset, std::int64_t now) const;
  void write(int offset, std::uint8_t value);
  [[nodiscard]] std::uint8_t read_palette(int offset) const;
  void write_palette(int offset, std::uint8_t value);

  // The signal's rates, in hundredths of a hertz, and the length of a field in master clocks.
  [[nodiscard]] std::int64_t line_rate() const;
  [[nodiscard]] std::int64_t field_rate() const;
  [[nodiscard]] std::int64_t field_length() const;

  // The picture of the field that has just ended, and the shape of the screen it fills.
  [[nodiscard]] emu::VideoView view() const;
  void blank();

  void sync_state(emu::StateArchive& archive);

private:
  // The registers as they shape a line. Horizontal times are in base clocks from the line's start.
  struct Shape {
    std::int64_t base_clock; // hertz
    int line;                // base clocks
    int half_lines;          // of a field
    int display_start;
    int display_length;
    int border_start;
    int border_end;
    int sync_start;
    int pixel;  // base clocks
    int planes; // 16 for true colour
    int words;  // of memory a line
    bool interlaced;
    bool doubled;
  };
  enum class Phase : std::uint8_t { kStart, kDisplay, kEnd };

  [[nodiscard]] int word(int offset) const {
    return registers_[static_cast<std::size_t>(offset)] << 8 | registers_[static_cast<std::size_t>(offset + 1)];
  }
  void set_word(int offset, int value);
  [[nodiscard]] int planes() const;
  [[nodiscard]] Shape shape() const;
  [[nodiscard]] std::uint32_t base() const;
  [[nodiscard]] std::uint32_t advance() const; // from one line of the memory to the next
  [[nodiscard]] std::uint32_t colour(int index) const;
  [[nodiscard]] bool in_display() const;
  [[nodiscard]] bool in_borders() const;
  void st_mode(int mode);
  void begin_line();
  void begin_field();
  void schedule();
  void lay_out();
  void draw_line(std::span<const std::uint8_t> ram, bool shown);
  void draw_pixels(std::span<const std::uint8_t> ram, std::span<std::uint32_t> line) const;

  Monitor monitor_;
  std::vector<std::uint32_t> screen_;
  int width_ = 0; // of the picture in it
  int height_ = 0;
  int top_ = 0;  // half-lines or rows above the picture
  int left_ = 0; // base clocks before it, from the line's start

  std::array<std::uint8_t, 256> registers_{};
  std::array<std::uint32_t, 256> palette_{}; // as written: red, green, nothing, blue
  bool st_shifter_ = false;
  Shape shape_{};
  Phase phase_ = Phase::kStart;
  int half_line_ = 0;
  bool second_ = false; // the second showing of a doubled line
  bool display_ = false;
  int fetched_ = 0;
  std::uint32_t address_ = 0; // of the line being shown
  std::int64_t line_start_ = 0;
  std::int64_t line_end_ = 0;
  std::int64_t fraction_ = 0; // of a master clock, over the base clock
  std::int64_t next_ = 0;
};

} // namespace vitrine::cores::falcon030

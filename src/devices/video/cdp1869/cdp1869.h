// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// A television standard for the CDP1869 and CDP1870. A line has 360 dots in both; the lines are counted from the end of
// the vertical blanking.
struct Cdp1869Timing {
  int lines;
  int predisplay_start; // the line before the display
  int display_end;
  int first_cell;    // where the picture starts, in cells of six dots
  int visible_lines; // what a television shows, from kFirstVisibleLine on
  int virtual_width; // of the visible part, in square pixels for `visible_lines` of them
};
inline constexpr Cdp1869Timing kCdp1869Pal = {312, 43, 260, 9, 294, 385};
inline constexpr Cdp1869Timing kCdp1869Ntsc = {262, 35, 228, 10, 242, 318};

// The CDP1869 and CDP1870 Video Interface System (VIS): 40 or 20 characters of 6 dots a row, each with its own shape
// and its own colours, over one coloured background, and a sound generator (Cdp1869Sound).
//
// The pair owns no memory. It scans a page memory for each character's code and a character memory for its dots, and
// while it isn't displaying it gives the CPU a way to both. PREDISPLAY, high from one line before the display to its
// end, warns the CPU: an access begun just before it still has that line to finish in.
//
//   OUT 3           bits 0-2 background, 3 tone on tone, 4 display off, 5-6 colour format, 7 forty characters
//   OUT 4, address  the tone (Cdp1869Sound)
//   OUT 5, address  bit 0 character memory access, 3 eight lines not nine, 5 sixteen lines, 6 two pages, 7 every
//                   line once, 8-15 the noise; the page memory address too when bit 0 is set
//   OUT 6, address  the page memory address for character memory access
//   OUT 7, address  the home address: what the first character shown is
//
// `Link` is the machine:
//
//   std::uint8_t page(std::uint16_t address);                                       // a character code
//   std::uint8_t character(std::uint16_t address, int line, std::uint8_t code);    // dots, 5 to 0; CCB0 6, CCB1 7
//   bool page_colour(std::uint16_t address, int line, std::uint8_t code);          // the PCB pin
//
// Time is in dots. The picture is drawn cell by cell as the beam passes, so a register changed in mid-screen shows from
// there on. The home address and display off are taken at the frame's start.
//
// Source: RCA's CDP1869C/CDP1870C/CDP1876C datasheet (RCA CMOS LSI databook, 1984). See the README.
template <class Link>
class Cdp1869 {
public:
  static constexpr int kCellDots = 6;
  static constexpr int kLineCells = 60;
  static constexpr int kLineDots = kLineCells * kCellDots;
  static constexpr int kPictureCells = 40;
  static constexpr int kFirstVisibleDot = 30;
  static constexpr int kVisibleDots = 294;
  static constexpr int kFirstVisibleLine = 10;

  // The colours: 0 to 7 as they are, bit 2 red, bit 1 blue, bit 0 green; then for each background its eight tones.
  static constexpr int kColours = 72;
  static constexpr std::array<std::uint32_t, kColours> kRgb = {
      0x000000, 0x00FF00, 0x0000FF, 0x00FFFF, 0xFF0000, 0xFFFF00, 0xFF00FF, 0xFFFFFF, //
      0x000000, 0xC9C9C9, 0x5D5D5D, 0xD9D9D9, 0x949494, 0xF2F2F2, 0xAAAAAA, 0xFFFFFF, //
      0x007000, 0x00FF00, 0x008E00, 0x5DFF5D, 0x00BC00, 0x94FF94, 0x00D800, 0xAAFFAA, //
      0x00009F, 0xB7B7FF, 0x0000FF, 0xC9C9FF, 0x7878FF, 0xE4E4FF, 0x9494FF, 0xF2F2FF, //
      0x006161, 0x00ECEC, 0x008383, 0x00FFFF, 0x00ADAD, 0x78FFFF, 0x00C8C8, 0x94FFFF, //
      0x8F0000, 0xFF9191, 0xA60000, 0xFFA8A8, 0xFF0000, 0xFFC9C9, 0xFF5D5D, 0xFFD9D9, //
      0x3E3E00, 0xD4D400, 0x6D6D00, 0xE5E500, 0x9D9D00, 0xFFFF00, 0xB3B300, 0xFFFF5D, //
      0x840084, 0xFF75FF, 0x9D009D, 0xFF91FF, 0xDD00DD, 0xFFB7FF, 0xFF00FF, 0xFFC9FF, //
      0x000000, 0xC9C9C9, 0x5D5D5D, 0xD9D9D9, 0x949494, 0xF2F2F2, 0xAAAAAA, 0xFFFFFF, //
  };

  Cdp1869(Link& link, const Cdp1869Timing& timing)
      : link_(link), timing_(timing), pixels_(static_cast<std::size_t>(kVisibleDots * timing.visible_lines), 0) {}

  // The beam back to the first line, as at power on.
  void restart() {
    line_ = 0;
    cell_ = 0;
    dots_ = 0;
    start_frame();
  }
  void reset() {
    write(3, 0, 0);
    write(5, 0, 0);
    write(6, 0, 0);
    write(7, 0, 0);
    display_off_ = false;
  }

  void advance(int dots) {
    dots_ += dots;
    while (dots_ >= kCellDots) {
      dots_ -= kCellDots;
      draw_cell();
      if (++cell_ == kLineCells) {
        cell_ = 0;
        end_line();
      }
    }
  }

  // The chip has page and character memory while this is true, the CPU while it is false.
  [[nodiscard]] bool displaying() const {
    return line_ > timing_.predisplay_start && line_ < timing_.display_end && !display_off_;
  }

  // The warning, a line early.
  [[nodiscard]] bool predisplay() const {
    return line_ >= timing_.predisplay_start && line_ < timing_.display_end && !display_off_;
  }

  // OUT 3 takes the byte; 5, 6 and 7 the address on the bus.
  void write(int port, std::uint8_t value, std::uint16_t address) {
    constexpr std::uint16_t kPageBits = 0x7FF;
    constexpr std::uint16_t kHomeBits = 0x7FC;
    switch (port) {
    case 3:
      background_ = static_cast<std::uint8_t>(value & 7);
      tone_on_tone_ = (value & 0x08) != 0;
      display_off_next_ = (value & 0x10) != 0;
      colour_format_ = (value >> 5) & 3;
      forty_ = (value & 0x80) != 0;
      break;
    case 5:
      character_access_ = (address & 0x01) != 0;
      eight_lines_ = (address & 0x08) != 0;
      sixteen_lines_ = (address & 0x20) != 0;
      two_pages_ = (address & 0x40) != 0;
      single_lines_ = (address & 0x80) != 0;
      page_address_ = character_access_ ? static_cast<std::uint16_t>(address & kPageBits) : std::uint16_t{0};
      break;
    case 6:
      page_address_ = static_cast<std::uint16_t>(address & kPageBits);
      break;
    case 7:
      home_ = static_cast<std::uint16_t>(address & kHomeBits);
      break;
    default:
      break;
    }
  }

  // Which page address a CPU access to page memory reaches, `offset` being the low eleven bits it gives.
  [[nodiscard]] std::uint16_t page_access(std::uint16_t offset) const {
    return character_access_ ? page_address_ : offset;
  }
  // The same for character memory: the page address whose code selects the character, and the line of it.
  [[nodiscard]] std::uint16_t character_access(std::uint16_t offset) const {
    if (!character_access_) {
      return offset;
    }
    return two_pages_ ? page_address_ : static_cast<std::uint16_t>(page_address_ & 0x3FF);
  }
  [[nodiscard]] int character_access_line(std::uint16_t offset) const { return offset & (two_pages_ ? 7 : 15); }

  [[nodiscard]] int lines_per_character() const {
    if (sixteen_lines_ && !two_pages_) {
      return 16;
    }
    return eight_lines_ ? 8 : 9;
  }
  // How many characters the page memory scanned holds; the picture wraps round there.
  [[nodiscard]] int page_size() const {
    // by forty characters, every line once, two pages, sixteen lines; 0: one screenful
    static constexpr std::array<int, 16> kSizes = {240, 240, 1200, 0, 960, 960, 1920, 0,
                                                   0,   240, 1200, 0, 960, 960, 1920, 0};
    const int index = (forty_ ? 8 : 0) | (single_lines_ ? 4 : 0) | (two_pages_ ? 2 : 0) | (sixteen_lines_ ? 1 : 0);
    const int size = kSizes[static_cast<std::size_t>(index)];
    if (size != 0) {
      return size;
    }
    const int height = lines_per_character() * (single_lines_ ? 1 : 2);
    const int rows = (timing_.display_end - timing_.predisplay_start - 1) / height;
    return columns() * std::max(rows, 1);
  }
  [[nodiscard]] std::uint16_t home() const { return home_; }
  [[nodiscard]] int columns() const { return forty_ ? kPictureCells : kPictureCells / 2; }

  [[nodiscard]] int line() const { return line_; }
  [[nodiscard]] int visible_lines() const { return timing_.visible_lines; }
  [[nodiscard]] int virtual_width() const { return timing_.virtual_width; }
  // The visible part of the raster: kVisibleDots x visible_lines(), each a colour of kRgb.
  [[nodiscard]] std::span<const std::uint8_t> pixels() const { return pixels_; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("CDP1869", 1, [&] {
      archive.sync("line", line_);
      archive.sync("cell", cell_);
      archive.sync("dots", dots_);
      archive.sync("row_start", row_start_);
      archive.sync("character_line", character_line_);
      archive.sync("repeat", repeat_);
      archive.sync("background", background_);
      archive.sync("tone_on_tone", tone_on_tone_);
      archive.sync("display_off", display_off_);
      archive.sync("display_off_next", display_off_next_);
      archive.sync("colour_format", colour_format_);
      archive.sync("forty", forty_);
      archive.sync("character_access", character_access_);
      archive.sync("eight_lines", eight_lines_);
      archive.sync("sixteen_lines", sixteen_lines_);
      archive.sync("two_pages", two_pages_);
      archive.sync("single_lines", single_lines_);
      archive.sync("page_address", page_address_);
      archive.sync("home", home_);
      archive.sync("dots_of_character", character_dots_);
      archive.sync("colour_of_character", character_colour_);
      archive.sync_array("pixels", std::span(pixels_)); // the lines of this frame already drawn
    });
  }

private:
  void start_frame() {
    display_off_ = display_off_next_;
    row_start_ = home_ % page_size();
    character_line_ = 0;
    repeat_ = false;
  }

  void end_line() {
    if (line_ > timing_.predisplay_start && line_ < timing_.display_end) {
      repeat_ = !single_lines_ && !repeat_;
      if (!repeat_ && ++character_line_ >= lines_per_character()) {
        character_line_ = 0;
        row_start_ = (row_start_ + columns()) % page_size();
      }
    }
    if (++line_ == timing_.lines) {
      line_ = 0;
      start_frame();
    }
  }

  void draw_cell() {
    const int row = line_ - kFirstVisibleLine;
    const int dot = cell_ * kCellDots - kFirstVisibleDot;
    if (row < 0 || row >= timing_.visible_lines || dot < 0 || dot >= kVisibleDots) {
      return;
    }
    std::uint8_t* out = pixels_.data() + static_cast<std::ptrdiff_t>(row) * kVisibleDots + dot;
    const int column = cell_ - timing_.first_cell;
    if (!displaying() || column < 0 || column >= kPictureCells) {
      std::fill_n(out, kCellDots, background_);
      return;
    }
    if (forty_ || (column & 1) == 0) {
      fetch(forty_ ? column : column / 2);
    }
    for (int index = 0; index < kCellDots; ++index) {
      const int bit = forty_ ? index : (index + (column & 1) * kCellDots) / 2;
      out[index] = ((character_dots_ << bit) & 0x20) != 0 ? character_colour_ : background_;
    }
  }

  void fetch(int column) {
    const auto address = static_cast<std::uint16_t>((row_start_ + column) % page_size());
    const std::uint8_t code = link_.page(address);
    character_dots_ = link_.character(address, character_line_, code);
    const int ccb0 = (character_dots_ >> 6) & 1;
    const int ccb1 = (character_dots_ >> 7) & 1;
    const int page = link_.page_colour(address, character_line_, code) ? 1 : 0;
    int red = ccb0;
    int blue = ccb1;
    int green = page;
    if (colour_format_ == 1) {
      blue = page;
      green = ccb1;
    } else if (colour_format_ >= 2) {
      red = page;
      blue = ccb0;
      green = ccb1;
    }
    const int colour = (red << 2) | (blue << 1) | green;
    character_colour_ = static_cast<std::uint8_t>(tone_on_tone_ ? 8 + background_ * 8 + colour : colour);
  }

  Link& link_;
  const Cdp1869Timing timing_;
  std::vector<std::uint8_t> pixels_;

  int line_ = 0;
  int cell_ = 0;
  int dots_ = 0;           // since the cell's start
  int row_start_ = 0;      // the page address of the row's first character
  int character_line_ = 0; // the line of the character shown
  bool repeat_ = false;    // its second time

  std::uint8_t background_ = 0;
  bool tone_on_tone_ = false;
  bool display_off_ = false;
  bool display_off_next_ = false;
  int colour_format_ = 0;
  bool forty_ = false;
  bool character_access_ = false;
  bool eight_lines_ = false;
  bool sixteen_lines_ = false;
  bool two_pages_ = false;
  bool single_lines_ = false;
  std::uint16_t page_address_ = 0;
  std::uint16_t home_ = 0;

  std::uint8_t character_dots_ = 0;
  std::uint8_t character_colour_ = 0;
};

} // namespace vitrine::devices

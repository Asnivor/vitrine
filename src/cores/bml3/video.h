// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/bml3/s1_picture.h"
#include "devices/video/crtc6845/crtc6845.h"
#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::bml3 {

// The Level 3's picture: an HD46505, 16K of memory with a colour beside each byte, and a byte shown as a character, as
// eight dots, as eight blocks of a 160x100 picture or, on the Mark 5, as a character drawn by the program. The S1 keeps
// all of it, with memory of its own for the characters and more dots behind them.
class Video {
public:
  static constexpr std::size_t kMemorySize = 0x4000;
  static constexpr std::size_t kFontSize = 0x1000;
  static constexpr std::size_t kPatternSize = 0x800;

  // Bits of a cell's colour. The lowest three are its green, red and blue.
  static constexpr std::uint8_t kReversed = 0x08;
  static constexpr std::uint8_t kGraphics = 0x10;
  static constexpr std::uint8_t kPattern = 0x20;
  static constexpr std::uint8_t kColourBits = 0x3F;

  Video();

  void load_font(std::span<const std::uint8_t> font) { font_.assign(font.begin(), font.end()); }
  // The S1's memory instead of the Level 3's. It must outlive this.
  void use(const S1Picture& picture) { s1_ = &picture; }
  void power_on();
  void reset();

  // ---- the registers ----
  void select(std::uint8_t value) { crtc_.write_index(value); }
  void write(std::uint8_t value) { crtc_.write_data(value); }
  [[nodiscard]] std::uint8_t read() { return static_cast<std::uint8_t>(crtc_.read_data()); }
  // 80 columns, the coarse picture, and the paper's colour.
  void set_mode(std::uint8_t value) { mode_ = value; }
  void set_tall_characters(bool tall) { tall_characters_ = tall; }
  // The program's characters: whether they are being written, and which of the three colours a write reaches.
  void set_pattern_writing(bool writing);
  void set_pattern_colours(std::uint8_t colours) { pattern_colours_ = colours & 7; }
  [[nodiscard]] bool pattern_writing() const { return pattern_writing_; }
  void write_pattern(std::size_t address, std::uint8_t value);

  // One cycle of the processor: a character of the picture's time, or two in 80 columns. True: the field's sync came.
  [[nodiscard]] bool clock() {
    field_ = false;
    clock_character();
    if (narrow_characters()) {
      clock_character();
    }
    return field_;
  }
  [[nodiscard]] emu::VideoView view() const;

  void sync_state(emu::StateArchive& archive);

  std::array<std::uint8_t, kMemorySize> memory{};
  std::array<std::uint8_t, kMemorySize> colours{};

private:
  using Crtc = devices::Crtc6845<Video>;
  friend Crtc;

  static constexpr std::uint8_t kWide = 0x80;
  static constexpr std::uint8_t kCoarse = 0x40;
  static constexpr std::uint8_t kPaper = 0x07;

  // ---- what the CRTC says ----
  void crtc_hsync_on();
  void crtc_hsync_off() {}
  void crtc_vsync_on();
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  [[nodiscard]] int crtc_split_address(int /*row*/, int /*line*/) const { return -1; }
  [[nodiscard]] bool crtc_has_split() const { return false; }

  // The S1's CRTC has 80 in a row whatever the width of the text.
  [[nodiscard]] bool narrow_characters() const { return s1_ != nullptr || (mode_ & kWide) != 0; }
  void clock_character();
  void clear_line();
  [[nodiscard]] int buffer_row() const;
  void draw_character(std::uint32_t* out, int dot_width);
  [[nodiscard]] int dots_of(std::uint8_t value, std::uint8_t colour, int line, int half) const;
  void draw_s1_character(std::uint32_t* out);
  [[nodiscard]] std::size_t pattern_colour(std::uint8_t value, int line, int dot) const;
  void draw_pattern(std::uint32_t* out, int dot_width, std::uint8_t value, int line) const;
  void sync_fields(emu::StateArchive& archive);
  [[nodiscard]] bool interlaced() const { return (crtc_.reg(kInterlaceRegister) & 3) == 3; }

  static constexpr int kInterlaceRegister = 8;

  Crtc crtc_{Crtc::Type::Type0, *this};
  std::vector<std::uint8_t> font_ = std::vector<std::uint8_t>(kFontSize);
  std::array<std::array<std::uint8_t, kPatternSize>, 3> patterns_{}; // blue, red, green
  std::vector<std::uint32_t> pixels_;
  const S1Picture* s1_ = nullptr;

  std::uint8_t mode_ = 0;
  bool tall_characters_ = false;
  bool pattern_fitted_ = false; // a program has asked for them
  bool pattern_writing_ = false;
  std::uint8_t pattern_colours_ = 0;

  bool two_fields_ = false; // the picture in the buffer is of two fields
  bool field_ = false;
  bool displayed_ = false; // this field has begun to show
  int line_ = 0;            // since the field's sync
  int first_line_ = 0;      // the one the picture begins on
  int shown_lines_ = 0;     // since that one, in this field
  int place_ = 0;           // since the line's sync, in characters of the 80
  bool cursor_ = false;     // on the first half of an S1's wide character
};

} // namespace vitrine::cores::bml3

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/samsung/spc1500.cpp (BSD-3-Clause, copyright-holder Miso Kim)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

#include "cores/spc1000/spc1500_video.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::spc1000 {
namespace {

constexpr std::size_t kMemorySize = 0xE000;
constexpr std::size_t kPatternsSize = 0x1800;
constexpr std::size_t kPlaneSize = 0x4000;
constexpr std::size_t kPatternPlane = 0x0800;
constexpr std::size_t kCells = 0x07FF;
constexpr std::size_t kCharacters = 0x1000;
constexpr std::size_t kGraphics = 0x2000;
constexpr std::uint16_t kFirstPort = 0x2000;

// The attributes.
constexpr std::uint8_t kColour = 0x07;
constexpr std::uint8_t kInverse = 0x08;
constexpr std::uint8_t kDefined = 0x20;
constexpr std::uint8_t kSecondFont = 0x40;

constexpr std::uint8_t kKorean = 0x80;    // a character of two bytes, in rows of 16 lines
constexpr std::uint8_t kPartAlone = 0xFA; // before the number of a single letter
constexpr std::uint8_t kTallRow = 15;     // register 9 with rows of 16 lines
constexpr std::size_t kTallFont = 0x1000;

// The window shown, from the start of the horizontal and the vertical pulse. BASIC's 40 columns start 144 dots after
// the first, its 80 columns 168; 192 lines start 38 after the second and games' 200 lines 34.
constexpr int kFirstDot = 120;
constexpr int kFirstLine = 14;
constexpr int kFineFirstLine = 12;

constexpr std::array<std::uint32_t, 8> kColours = {0xFF000000, 0xFF0000FF, 0xFFFF0000, 0xFFFF00FF,
                                                   0xFF00FF00, 0xFF00FFFF, 0xFFFFFF00, 0xFFFFFFFF};

unsigned bit_of(unsigned value, int bit) { return (value >> bit) & 1u; }

} // namespace

Spc1500Video::Spc1500Video(std::vector<std::uint8_t> font, bool fine)
    : crtc_(Crtc::Type::Type0, *this), font_(std::move(font)), memory_(kMemorySize), patterns_(kPatternsSize),
      fine_(fine) {
  picture_.resize(static_cast<std::size_t>(kWidth) * static_cast<std::size_t>(fine_ ? kFineLines : kLines));
  shown_.resize(picture_.size());
}

void Spc1500Video::power_on(std::int64_t now) {
  std::fill(memory_.begin(), memory_.end(), std::uint8_t{0});
  std::fill(patterns_.begin(), patterns_.end(), std::uint8_t{0});
  crtc_.hard_reset();
  palette_ = {};
  priority_ = 0;
  narrow_ = false;
  next_character_ = now;
}

emu::VideoView Spc1500Video::view() const {
  return fine_ ? emu::VideoView{shown_.data(), kWidth, kFineLines, kWidth, kWidth, kFineLines, 1}
               : emu::VideoView{shown_.data(), kWidth, kLines, kWidth, kWidth, 2 * kLines, 1};
}

// ---- memory ----

// The first 8K are the attributes and the characters, 2K each and both twice over.
std::size_t Spc1500Video::index(std::uint16_t port) {
  constexpr std::uint16_t kGraphicsPort = 0x4000;
  constexpr std::uint16_t kRepeat = 0x0800;
  const auto place = static_cast<std::uint16_t>(port < kGraphicsPort ? port & ~kRepeat : port);
  return static_cast<std::size_t>(place) - kFirstPort;
}

// Each quarter of the ports leaves one plane out; the first writes all three.
void Spc1500Video::write_planes(std::uint16_t port, std::uint8_t value) {
  const std::size_t quarter = port / kPlaneSize;
  for (std::size_t plane = 0; plane < 3; ++plane) {
    if (quarter != plane + 1) {
      memory_[kGraphics + plane * kPlaneSize + port % kPlaneSize] = value;
    }
  }
}

// Which character the pattern ports reach is the one the 6845 has on its address lines. Programs write its number into
// a cell past the screen's end and wait for the vertical blanking, so the cells are looked at instead, as MAME does.
std::uint8_t Spc1500Video::pattern_character() {
  constexpr std::array<std::size_t, 4> kLastCells = {0x7FF, 0x3FF, 0x5FF, 0x1FF};
  std::size_t cell = kLastCells[1];
  for (const std::size_t last : kLastCells) {
    if ((memory_[last] & kDefined) != 0) {
      cell = last;
      break;
    }
  }
  const std::uint8_t character = memory_[kCharacters + cell];
  pattern_attribute_ = memory_[cell];
  if (character != pattern_character_) {
    pattern_character_ = character;
    pattern_row_ = {};
  }
  return character;
}

std::uint8_t Spc1500Video::read_pattern(std::size_t port) {
  const std::size_t character = pattern_character();
  const std::size_t plane = port == 0 ? 2 : port - 1;
  std::uint8_t& row = pattern_row_[plane];
  const std::uint8_t value = (pattern_attribute_ & kDefined) != 0
                                 ? patterns_[plane * kPatternPlane + ((character * 8 + row) & (kPatternPlane - 1))]
                                 : font_[(last_row_ == kTallRow ? kTallFont : 0) + character * 16 + row];
  row = row >= last_row_ || row >= kTallRow ? std::uint8_t{0} : static_cast<std::uint8_t>(row + 1);
  return value;
}

void Spc1500Video::write_pattern(std::size_t port, std::uint8_t value) {
  if (port == 0) {
    return;
  }
  const std::size_t character = pattern_character();
  std::uint8_t& row = pattern_row_[port - 1];
  patterns_[(port - 1) * kPatternPlane + ((character * 8 + row) & (kPatternPlane - 1))] = value;
  row = static_cast<std::uint8_t>((row + 1) & 7);
}

void Spc1500Video::write_crtc(bool data, std::uint8_t value) {
  constexpr std::uint8_t kLastRow = 9;
  if (!data) {
    crtc_index_ = value & 0x1F;
    crtc_.write_index(value);
    return;
  }
  if (crtc_index_ == kLastRow) {
    last_row_ = value & 0x1F;
  }
  crtc_.write_data(value);
}

// ---- the picture ----

void Spc1500Video::crtc_hsync_on() {
  beam_dot_ = 0;
  ++beam_line_;
}

void Spc1500Video::crtc_vsync_on() {
  constexpr int kLeastLines = 100; // before the ROM has set the chip it makes a field out of a few characters
  if (beam_line_ > kLeastLines) {
    shown_ = picture_;
    std::fill(picture_.begin(), picture_.end(), kColours[0]);
  }
  beam_line_ = 0;
  field_ = true;
}

void Spc1500Video::run_to(std::int64_t now) {
  const int dot_ticks = fine_ ? kFineTicksPerDot : kTicksPerDot;
  while (next_character_ <= now) {
    crtc_.clock();
    if (crtc_.disptmg()) {
      draw();
    } else {
      second_half_ = false;
    }
    const int dots = narrow_ ? 8 : 16;
    beam_dot_ += dots;
    next_character_ += static_cast<std::int64_t>(dots) * dot_ticks;
  }
}

// The palette has a bit for each colour in each plane's register. BASIC writes noughts for a picture without it, and
// it isn't used with 400 lines.
std::uint8_t Spc1500Video::colour(std::uint8_t code) const {
  if (fine_ || (palette_[0] | palette_[1] | palette_[2]) == 0) {
    return code;
  }
  return static_cast<std::uint8_t>(bit_of(palette_[0], code) | (bit_of(palette_[1], code) << 1) |
                                   (bit_of(palette_[2], code) << 2));
}

// Two bytes hold a syllable's three letters, five bits each. Each letter has several shapes, which depend on the vowel
// and on whether there is a last letter; a dot of the syllable is paper where all three have paper (a one).
std::uint8_t Spc1500Video::korean_half(std::size_t cell, std::size_t row) const {
  constexpr std::size_t kLetter = 32;
  constexpr std::size_t kSet = 0x400;
  constexpr std::size_t kFirstFont = 0x2000;
  constexpr std::size_t kVowelFont = 0x4000;
  constexpr std::size_t kLastFont = 0x6000;
  constexpr std::array<std::uint8_t, 32> kFirstShape = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 3, 5, 5,
                                                        1, 1, 5, 3, 3, 5, 5, 5, 1, 1, 3, 3, 5, 1, 1, 1};
  constexpr std::array<std::uint8_t, 32> kLastShape = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2,
                                                       1, 1, 2, 2, 2, 2, 2, 2, 1, 1, 2, 2, 1, 1, 1, 1};
  const std::size_t first_cell = second_half_ ? (cell - 1) & kCells : cell;
  const unsigned high = memory_[kCharacters + first_cell];
  const unsigned low = memory_[kCharacters + ((first_cell + 1) & kCells)];
  const std::size_t line = row + (second_half_ ? 16u : 0u);
  if (high == kPartAlone) {
    return font_[(kLastFont + low * kLetter + line) & (kFontSize - 1)];
  }
  const std::size_t first = (high >> 2) & 31u;
  const std::size_t vowel = ((high << 3) | (low >> 5)) & 31u;
  const std::size_t last = low & 31u;
  const std::size_t first_shape = kFirstShape[vowel] - (last == 0 ? 1u : 0u);
  const std::size_t last_shape = kLastShape[vowel] - 1u;
  return static_cast<std::uint8_t>(font_[kFirstFont + first * kLetter + first_shape * kSet + line] &
                                   font_[kVowelFont + vowel * kLetter + (last == 0 ? 0u : kSet) + line] &
                                   font_[kLastFont + last * kLetter + last_shape * kSet + line]);
}

void Spc1500Video::draw() {
  const std::size_t cell = static_cast<std::size_t>(crtc_.vma()) & kCells;
  const auto row = static_cast<std::size_t>(crtc_.ra() & 0x0F);
  const bool tall = last_row_ == kTallRow;
  const std::size_t lower = tall && row >= 8 ? 0x400 : 0;
  const std::size_t dots_at = kGraphics + ((row & 7) << 11) + ((cell + lower) & kCells);
  const unsigned blue = memory_[dots_at];
  const unsigned red = memory_[dots_at + kPlaneSize];
  const unsigned green = memory_[dots_at + 2 * kPlaneSize];

  const std::uint8_t character = memory_[kCharacters + cell];
  const std::uint8_t attribute = memory_[cell];
  const bool korean = tall && (second_half_ || (character & kKorean) != 0);
  // both halves have the first one's attributes
  const std::uint8_t used = korean && second_half_ ? memory_[(cell - 1) & kCells] : attribute;
  const std::uint8_t ink = used & kColour;
  const bool defined = !korean && (attribute & kDefined) != 0;

  std::uint8_t paper = 0; // a one where the graphics show
  std::array<unsigned, 3> own{};
  if (korean) {
    paper = korean_half(cell, row);
  } else if (defined) {
    const std::size_t at = (character * (std::size_t{last_row_} + 1) + row) & (kPatternPlane - 1);
    own = {patterns_[at], patterns_[at + kPatternPlane], patterns_[at + 2 * kPatternPlane]};
    paper = static_cast<std::uint8_t>(~(own[0] | own[1] | own[2])); // the demo's dashboard needs it, unlike MAME
  } else if (character == 0 && (attribute == 0 || (attribute & kInverse) != 0)) { // inverse: BASIC's cursor
    paper = 0xFF;
  } else {
    const std::size_t set = tall ? kTallFont : (attribute & kSecondFont) != 0 ? 0x800u : 0u;
    paper = font_[set + std::size_t{character} * 16 + row];
  }
  if (!defined && (used & kInverse) != 0) {
    paper = static_cast<std::uint8_t>(~paper);
  }
  second_half_ = korean && !second_half_;

  const int y = beam_line_ - (fine_ ? kFineFirstLine : kFirstLine);
  if (y < 0 || y >= (fine_ ? kFineLines : kLines)) {
    return;
  }
  std::uint32_t* const line = picture_.data() + static_cast<std::ptrdiff_t>(y) * kWidth;
  const int dot_width = narrow_ ? 1 : 2;
  int x = beam_dot_ - kFirstDot;
  for (int bit = 7; bit >= 0; --bit) {
    const auto graphics =
        static_cast<std::uint8_t>(bit_of(blue, bit) | (bit_of(red, bit) << 1) | (bit_of(green, bit) << 2));
    std::uint8_t shown = 0;
    if (bit_of(paper, bit) != 0 || bit_of(priority_, graphics) != 0) {
      shown = colour(graphics);
    } else if (defined) {
      constexpr std::uint8_t kWhite = 7; // takes the attribute's colour
      const auto dot =
          static_cast<std::uint8_t>(bit_of(own[0], bit) | (bit_of(own[1], bit) << 1) | (bit_of(own[2], bit) << 2));
      shown = dot == kWhite ? ink : dot;
    } else {
      shown = colour(ink);
    }
    for (int copy = 0; copy < dot_width; ++copy, ++x) {
      if (x >= 0 && x < kWidth) {
        line[x] = kColours[shown];
      }
    }
  }
}

void Spc1500Video::sync_state(emu::StateArchive& archive) {
  archive.section("spc1500_video", 1, [&] {
    crtc_.sync_state(archive);
    archive.sync_array("memory", std::span(memory_));
    archive.sync_array("patterns", std::span(patterns_));
    archive.sync_array("picture", std::span(picture_));
    archive.sync_array("shown", std::span(shown_));
    archive.sync("narrow", narrow_);
    archive.sync("field", field_);
    archive.sync("second_half", second_half_);
    archive.sync("next_character", next_character_);
    archive.sync("beam_dot", beam_dot_);
    archive.sync("beam_line", beam_line_);
    archive.sync_array("palette", std::span(palette_));
    archive.sync("priority", priority_);
    archive.sync("crtc_index", crtc_index_);
    archive.sync("last_row", last_row_);
    archive.sync("pattern_character", pattern_character_);
    archive.sync("pattern_attribute", pattern_attribute_);
    archive.sync_array("pattern_row", std::span(pattern_row_));
  });
}

} // namespace vitrine::cores::spc1000

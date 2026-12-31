// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Curt Coder
// Derived from: MAME @ db241df3f0
//               src/mame/trs/tandy2k.cpp and src/devices/video/crt9007.cpp (the CRT9007's registers, how a row's
//               address is found, the attribute bits, the graphics board's planes and the palette)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/tandy2000/video.h"

#include <algorithm>

namespace vitrine::cores::tandy2000 {

namespace {

constexpr int kLines = 440;
constexpr int kSyncLine = 410; // where the vertical synchronisation is taken to begin

// The CRT9007's registers.
constexpr int kCharactersPerRow = 0x01; // less one
constexpr int kVerticalSyncWidth = 0x04;
constexpr int kRowsPerFrame = 0x07; // less one
constexpr int kLinesPerRow = 0x08;  // less one, in the low five bits
constexpr int kTableStartLow = 0x0C;
constexpr int kTableStartHigh = 0x0D; // and the way of addressing in bits 6 and 7
constexpr int kStart = 0x15;
constexpr int kReset = 0x16;
constexpr int kCursorRow = 0x18;
constexpr int kCursorColumn = 0x19;
constexpr int kInterruptEnable = 0x1A;
constexpr int kReadCursorRow = 0x38;
constexpr int kReadCursorColumn = 0x39;
constexpr int kStatus = 0x3A;

constexpr int kRowTable = 2; // the way of addressing in which a table has each row's address

// The status register, and the interrupt enables with the same bits.
constexpr int kInterruptPending = 0x80;
constexpr int kVerticalRetrace = 0x40;
constexpr int kLightPen = 0x20;
constexpr int kOddField = 0x04;

// A character's attributes, the high byte of its word.
constexpr int kReverse = 0x80;
constexpr int kIntense = 0x40;
constexpr int kBlink = 0x20;
constexpr int kBlank = 0x04;
constexpr int kMode = 0x18; // the CRT9021's MS1 and MS0
constexpr int kWideGraphics = 0x00;
constexpr int kThinGraphics = 0x10;
constexpr int kUnderlined = 0x18;

// A row's attributes, the top two bits of its address in the table.
constexpr int kDoubleWidth = 1;
constexpr int kDoubleBottom = 3;

constexpr std::uint32_t kBlack = 0xFF000000;

// A line of a character's cell as the standard CRT9021 makes it, its first dot in bit 9. What follows the eight dots of
// the data is the backfill, which cells of ten dots show.
constexpr int kCellDots = 10;
constexpr int kWholeLine = 0x3FF;

// Eight blocks: D7 to D4 down the left side, D3 to D0 down the right.
int wide_graphics(int data, int line) {
  const int block = std::min(line / 3, 3);
  return ((data << block & 0x80) != 0 ? 0x3C0 : 0) | ((data << block & 0x08) != 0 ? 0x03F : 0);
}

// Eight strokes, for frames and forms.
int thin_graphics(int data, int line) {
  constexpr int kMiddleLine = 5, kLowerLine = 11;
  constexpr int kLeft = 0x200, kMiddle = 0x020, kRight = 0x003;
  const auto on = [data](int bit) { return (data >> bit & 1) != 0; };
  int dots = (on(7) ? kLeft : 0) | (on(6) ? kRight : 0) | (on(line <= kMiddleLine ? 0 : 1) ? kMiddle : 0);
  if (line == 0 && on(4)) {
    dots = kWholeLine;
  } else if (line == kMiddleLine) {
    dots |= (on(2) ? 0x3E0 : 0) | (on(3) ? 0x03F : 0);
  } else if (line == kLowerLine && on(5)) {
    dots = kWholeLine;
  }
  return dots;
}

// The shape's dots, and the first of them again as the backfill.
int character_dots(int shape, int line, bool underlined) {
  constexpr int kUnderline = 11;
  return underlined && line == kUnderline ? kWholeLine : shape << 2 | ((shape & 0x80) != 0 ? 3 : 0);
}

} // namespace

Video::Video()
    : shapes_(kShapeBytes), planes_(kPlanes * kPlaneBytes),
      pixels_(static_cast<std::size_t>(kMostWidth) * kViewHeight, kBlack) {
  next_event_ = line_time(kHeight);
}

void Video::reset() {
  regs_.fill(0);
  status_ = 0;
  started_ = false;
  text_base_ = 0;
  fast_clock_ = false;
  eight_dots_ = true;
  plane_control_ = 0;
  cpu_plane_ = kNoPlane;
}

std::uint8_t Video::read(int reg) {
  switch (reg & 0x3F) {
  case kStart:
    started_ = true;
    return 0;
  case kReset:
    started_ = false;
    status_ = 0;
    return 0;
  case kReadCursorRow:
    return regs_[kCursorRow];
  case kReadCursorColumn:
    return regs_[kCursorColumn];
  case kStatus: {
    const std::uint8_t value = status_;
    status_ = static_cast<std::uint8_t>(status_ & ~kInterruptPending); // reading it takes the interrupt away
    return value;
  }
  default:
    return 0;
  }
}

void Video::write(int reg, std::uint8_t value) {
  reg &= 0x3F;
  if (reg == kStart) {
    started_ = true;
  } else if (reg == kReset) {
    started_ = false;
    status_ = 0;
  } else {
    regs_[static_cast<std::size_t>(reg)] = value;
  }
}

// Bits 0 to 4: A15 to A19 of the text. Bit 5: the dot clock, 28 MHz and not 22.4. Bit 6: eight dots to a character
// and not ten. Bit 7 chooses what the monochrome monitor shows.
void Video::write_address_control(std::uint8_t value) {
  text_base_ = static_cast<std::uint8_t>(value & 0x1F);
  fast_clock_ = (value & 0x20) != 0;
  eight_dots_ = (value & 0x40) != 0;
}

void Video::write_plane_control(std::uint8_t value) {
  plane_control_ = value;
  const int chosen = value & 7;
  cpu_plane_ = chosen == 1 ? 0 : chosen == 2 ? 1 : chosen == 4 ? 2 : kNoPlane;
}

std::int64_t Video::line_time(int line) const { return frame_start_ + std::int64_t{kFrameClocks} * line / kLines; }

void Video::run_to(std::int64_t now, std::span<const std::uint8_t> memory) {
  while (now >= next_event_) {
    switch (phase_) {
    case Phase::kPicture: // the last line of the picture has been shown
      draw(memory);
      ++frames_;
      phase_ = Phase::kBeforeSync;
      next_event_ = line_time(kSyncLine);
      break;
    case Phase::kBeforeSync: // the synchronisation begins: the status is cleared but for two bits
      status_ = static_cast<std::uint8_t>(status_ & (kLightPen | kInterruptPending));
      phase_ = Phase::kSync;
      next_event_ = line_time(kSyncLine + std::clamp<int>(regs_[kVerticalSyncWidth], 1, kLines - kSyncLine - 1));
      break;
    case Phase::kSync: // and ends, which is the vertical retrace's interrupt
      odd_field_ = !odd_field_;
      status_ = static_cast<std::uint8_t>(status_ | kVerticalRetrace | (odd_field_ ? kOddField : 0));
      if ((regs_[kInterruptEnable] & kVerticalRetrace) != 0) {
        status_ = static_cast<std::uint8_t>(status_ | kInterruptPending);
      }
      phase_ = Phase::kPicture;
      frame_start_ += kFrameClocks;
      next_event_ = line_time(kHeight);
      break;
    }
  }
}

// ---- the picture ----

std::uint32_t Video::colour(int index) const {
  const int value = palette_[static_cast<std::size_t>(index & 7)];
  const int intensity = value >> 3 & 1;
  const auto level = [intensity](bool on) { return static_cast<std::uint32_t>(((on ? 2 : 0) | intensity) * 0x55); };
  return kBlack | level((value & 4) != 0) << 16 | level((value & 2) != 0) << 8 | level((value & 1) != 0);
}

void Video::draw(std::span<const std::uint8_t> memory) {
  std::ranges::fill(pixels_, kBlack);
  if ((plane_control_ & 0x20) != 0) {
    draw_graphics();
  } else if (started_) {
    draw_text(memory);
  }
}

void Video::draw_text(std::span<const std::uint8_t> memory) {
  const int cell = eight_dots_ ? 8 : 10;
  width_ = kColumns * cell + 2 * kBorderX;
  const int rows = std::min(regs_[kRowsPerFrame] + 1, kRows);
  const int columns = std::min(regs_[kCharactersPerRow] + 1, kColumns);
  const int row_lines = std::min((regs_[kLinesPerRow] & 0x1F) + 1, kRowLines);
  const int table = (regs_[kTableStartHigh] & 0x3F) << 8 | regs_[kTableStartLow];
  const bool by_table = regs_[kTableStartHigh] >> 6 == kRowTable;
  const bool cursor_shown = (frames_ & 0x08) == 0; // the cursor blinks every 16 frames, a character every 32
  const bool blinked_out = (frames_ & 0x10) != 0;
  // The CRT9007 addresses 16K of words, which lie wherever the address control puts them.
  const auto word = [&](int address) -> int {
    const std::size_t at = static_cast<std::size_t>(text_base_) << 15 | static_cast<std::size_t>(address & 0x3FFF) << 1;
    return at + 1 < memory.size() ? memory[at] | memory[at + 1] << 8 : 0xFFFF;
  };
  const std::array<std::uint32_t, 4> pens = {colour(4), colour(5), colour(6), colour(7)};

  for (int row = 0; row < rows; ++row) {
    int address = table + row * columns;
    int row_attributes = 0;
    if (by_table) { // two words a row, of which the low bytes are the address
      const int entry = (word(table + 2 * row) & 0xFF) | (word(table + 2 * row + 1) & 0xFF) << 8;
      address = entry & 0x3FFF;
      row_attributes = entry >> 14;
    }
    const int stretch = row_attributes != 0 ? 2 : 1; // the three kinds of wide row have half as many characters
    for (int column = 0; column < columns / stretch; ++column) {
      const int character = word(address + column);
      const int attributes = character >> 8;
      const bool cursor = cursor_shown && row == regs_[kCursorRow] && column == regs_[kCursorColumn];
      const std::size_t pen = (attributes & kIntense) != 0 ? 2 : 0;
      for (int line = 0; line < row_lines; ++line) {
        int shape_line = line;
        if (row_attributes > kDoubleWidth) { // twice as high: the top half or the bottom half
          shape_line = line / 2 + (row_attributes == kDoubleBottom ? kRowLines / 2 : 0);
        }
        const int data = character & 0xFF;
        const int mode = attributes & kMode;
        int dots = mode == kWideGraphics   ? wide_graphics(data, shape_line)
                   : mode == kThinGraphics ? thin_graphics(data, shape_line)
                                           : character_dots(shapes_[static_cast<std::size_t>(data << 4 | shape_line)],
                                                            shape_line, mode == kUnderlined);
        if ((attributes & kBlank) != 0 || ((attributes & kBlink) != 0 && blinked_out)) {
          dots = 0;
        }
        if ((attributes & kReverse) != 0) {
          dots ^= kWholeLine;
        }
        const std::size_t y = static_cast<std::size_t>(kBorderY + row * kRowLines + line);
        std::uint32_t* out = &pixels_[y * kMostWidth + static_cast<std::size_t>(kBorderX + column * cell * stretch)];
        for (int dot = 0; dot < cell; ++dot) {
          const bool lit = ((dots >> (kCellDots - 1 - dot) & 1) != 0) != cursor;
          for (int repeat = 0; repeat < stretch; ++repeat) {
            *out++ = pens[pen | (lit ? 1U : 0U)];
          }
        }
      }
    }
  }
}

// Three planes of 80 bytes a line, the first dot in bit 7: a colour's number from a bit of each.
void Video::draw_graphics() {
  constexpr int kLineBytes = 80;
  width_ = kLineBytes * 8 + 2 * kBorderX;
  std::array<std::uint32_t, 8> pens{};
  for (int index = 0; index < 8; ++index) {
    pens[static_cast<std::size_t>(index)] = colour(index);
  }
  for (int y = 0; y < kHeight; ++y) {
    std::uint32_t* out = &pixels_[static_cast<std::size_t>(kBorderY + y) * kMostWidth + kBorderX];
    for (int column = 0; column < kLineBytes; ++column) {
      const std::size_t at = static_cast<std::size_t>(y * kLineBytes + column);
      const int first = planes_[at];
      const int second = planes_[kPlaneBytes + at];
      const int third = planes_[2 * kPlaneBytes + at];
      for (int bit = 7; bit >= 0; --bit) {
        const int index = (first >> bit & 1) | (second >> bit & 1) << 1 | (third >> bit & 1) << 2;
        *out++ = pens[static_cast<std::size_t>(index)];
      }
    }
  }
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    archive.sync_array("regs", std::span(regs_));
    archive.sync("status", status_);
    archive.sync("started", started_);
    archive.sync("odd_field", odd_field_);
    archive.sync("text_base", text_base_);
    archive.sync("fast_clock", fast_clock_);
    archive.sync("eight_dots", eight_dots_);
    archive.sync("plane_control", plane_control_);
    archive.sync("cpu_plane", cpu_plane_);
    archive.sync_array("palette", std::span(palette_));
    archive.sync_array("shapes", std::span(shapes_));
    archive.sync_array("planes", std::span(planes_));
    archive.sync("width", width_);
    archive.sync("frame_start", frame_start_);
    archive.sync("next_event", next_event_);
    std::uint8_t phase = static_cast<std::uint8_t>(phase_);
    archive.sync("phase", phase);
    phase_ = static_cast<Phase>(phase);
    archive.sync("frames", frames_);
  });
}

} // namespace vitrine::cores::tandy2000

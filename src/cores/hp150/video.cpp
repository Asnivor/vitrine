// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Pascal Gervaix, Curt Coder
// Derived from: MAME @ 9c3f2240e3 src/mame/hp/hp150.cpp (where the picture is and how a cell becomes dots) and
//               src/devices/video/crt9007.cpp (the controller's interrupts)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew for Vitrine, with what MAME
// leaves out from HP's Technical Reference Manual (45625-90001).

#include "cores/hp150/video.h"

#include <algorithm>

namespace vitrine::cores::hp150 {

namespace {

// The attribute latch.
constexpr std::uint8_t kGraphicsOn = 0x01;
constexpr std::uint8_t kBlockCursor = 0x02;
constexpr std::uint8_t kCursorBlinks = 0x04; // the cursor is dark now
constexpr std::uint8_t kTextBlinks = 0x08;   // and so are the characters that blink
constexpr std::uint8_t kTextOn = 0x10;
constexpr std::uint32_t kLatch = 0x30BE;

// The controller's registers.
constexpr unsigned kTableLow = 0x0C, kTableHigh = 0x0D, kStart = 0x15, kReset = 0x16;
constexpr unsigned kCursorRow = 0x18, kCursorColumn = 0x19, kInterrupts = 0x1A;
constexpr unsigned kCursorRowRead = 0x38, kCursorColumnRead = 0x39, kStatus = 0x3A;
constexpr std::uint8_t kRetrace = 0x40;

// A frame's lines: 12 before the characters', 27 rows of 14, 6 after them, then the retrace.
constexpr int kTextStart = 12;
constexpr int kTextTop = 5; // in the picture: the graphics begin five lines before the characters
constexpr int kPictureStart = kTextStart - kTextTop;
constexpr int kRows = 27;
constexpr int kRowLines = 14;
constexpr int kRetraceStart = kTextStart + kRows * kRowLines + 6;

constexpr int kColumns = 80;
constexpr int kCellWidth = 18; // half dots
constexpr int kTextLeft = 54;
constexpr int kGraphicsDot = 3;
constexpr int kUnderline = 12;
constexpr int kCursorLines = 12; // the last two are the cursor's

// A cell's second byte.
constexpr std::uint8_t kSet = 0x07, kBlinks = 0x08, kInverse = 0x10, kUnderlined = 0x20, kHalfBright = 0x40;
constexpr std::uint8_t kHidden = 0x80;
constexpr std::uint8_t kLineDrawing = 2;

} // namespace

void Video::power_on() {
  text_.fill(0);
  graphics_.fill(0);
  registers_.fill(0);
  status_ = 0;
  latch_ = 0;
  std::ranges::fill(picture_, inks_[0]);
}

std::uint8_t Video::peek(std::uint32_t offset) const {
  if (offset < kTextBytes) {
    return text_[offset];
  }
  return is_register(offset) ? const_cast<Video*>(this)->read_register(offset >> 1 & 0x3F, true) : std::uint8_t{0xFF};
}

std::uint8_t Video::read(std::uint32_t offset) {
  return is_register(offset) ? read_register(offset >> 1 & 0x3F, false) : peek(offset);
}

std::uint8_t Video::read_register(unsigned number, bool look) {
  switch (number) {
  case kCursorRowRead:
    return registers_[kCursorRow];
  case kCursorColumnRead:
    return registers_[kCursorColumn];
  case kStatus: {
    const std::uint8_t value = status_;
    if (!look) {
      status_ &= static_cast<std::uint8_t>(~kPending);
    }
    return value;
  }
  case kReset:
    if (!look) {
      status_ = 0;
    }
    return 0;
  case kStart:
    return 0;
  default:
    return registers_[number];
  }
}

void Video::write(std::uint32_t offset, std::uint8_t value) {
  if (offset < kTextBytes) {
    text_[offset] = value;
  } else if (offset == kLatch) {
    latch_ = value;
  } else if (is_register(offset)) {
    const unsigned number = offset >> 1 & 0x3F;
    registers_[number] = value;
    if (number == kReset) {
      status_ = 0;
    }
  }
}

void Video::signal(std::uint8_t reason) {
  status_ |= reason;
  if ((registers_[kInterrupts] & reason) != 0) {
    status_ |= kPending;
  }
}

void Video::start_line(int line) {
  if (line >= kPictureStart && line < kPictureStart + kHeight) {
    draw_line(line - kPictureStart);
  }
  if (line == kRetraceStart) { // the picture's last line, which the graphics fill
    signal(kRetrace);
  } else if (line == 0) {
    status_ &= kPending; // the retrace is over
  }
}

void Video::draw_line(int y) {
  std::array<std::uint8_t, kWidth> graphics{};
  if ((latch_ & kGraphicsOn) != 0) {
    constexpr int kLineBytes = kWidth / kGraphicsDot / 8;
    const std::uint8_t* const line = graphics_.data() + static_cast<std::ptrdiff_t>(y) * kLineBytes;
    for (int dot = 0; dot < kWidth / kGraphicsDot; ++dot) {
      if ((line[dot / 8] >> (dot % 8) & 1) != 0) {
        std::fill_n(graphics.begin() + dot * kGraphicsDot, kGraphicsDot, std::uint8_t{1});
      }
    }
  }
  std::uint32_t* const out = picture_.data() + static_cast<std::ptrdiff_t>(y) * kWidth;
  std::ranges::transform(graphics, out, [this](std::uint8_t on) { return inks_[on != 0 ? 2 : 0]; });
  const int line = y - kTextTop;
  if ((latch_ & kTextOn) != 0 && line >= 0 && line < kRows * kRowLines) {
    draw_text(line / kRowLines, line % kRowLines, graphics, out);
  }
}

void Video::draw_text(int row, int line, std::span<std::uint8_t, kWidth> graphics, std::uint32_t* out) const {
  const auto byte = [this](std::size_t at) { return text_[at % kTextBytes]; };
  constexpr unsigned kCells = 0x3FFF;
  const std::size_t entry = ((registers_[kTableLow] | registers_[kTableHigh] << 8) & kCells) * std::size_t{2} +
                            static_cast<std::size_t>(row) * 4;
  const std::size_t first = ((byte(entry) | byte(entry + 2) << 8) & kCells) * std::size_t{2};
  bool ended = false;
  for (int column = 0; column < kColumns; ++column) {
    const std::size_t cell = first + static_cast<std::size_t>(column) * 2;
    const std::uint8_t code = byte(cell);
    ended = ended || (code & 0x80) != 0; // which blanks the rest of the row
    const std::uint8_t look = ended ? std::uint8_t{0} : byte(cell + 1);
    // Two columns of the buffer to a dot, the leftmost as bit 17.
    std::uint32_t dots = 0;
    const bool hidden =
        ended || code < 0x20 || (look & kHidden) != 0 || ((look & kBlinks) != 0 && (latch_ & kTextBlinks) != 0);
    if (!hidden) {
      const std::uint8_t glyph =
          glyphs_[((look & kSet) * std::size_t{128} + code) * 16 + static_cast<std::size_t>(line)];
      for (int dot = 0; dot < 7; ++dot) {
        if ((glyph >> (6 - dot) & 1) == 0) {
          dots |= 3u << (14 - dot * 2);
        }
      }
      if ((look & kSet) == kLineDrawing && (dots & 0xC) != 0) { // drawn lines meet across the gap
        dots |= 0xF;
      }
      if ((glyph & 0x80) != 0) {
        dots >>= 1;
      }
    }
    constexpr std::uint32_t kAll = (1u << kCellWidth) - 1;
    if ((look & kUnderlined) != 0 && line == kUnderline) {
      dots = kAll;
    }
    std::uint32_t inverse = (look & kInverse) != 0 ? kAll : 0;
    if (row == registers_[kCursorRow] && column == registers_[kCursorColumn] && (latch_ & kCursorBlinks) == 0) {
      if ((latch_ & kBlockCursor) != 0) {
        inverse ^= kAll;
      } else if (line >= kCursorLines) {
        dots = kAll;
      }
    }
    if (dots == 0 && inverse == 0) {
      continue;
    }
    const std::uint32_t ink = inks_[(look & kHalfBright) != 0 ? 1 : 2];
    const int left = kTextLeft + column * kCellWidth;
    for (int x = 0; x < kCellWidth; ++x) {
      const bool on = (dots >> (kCellWidth - 1 - x) & 1) != 0 || graphics[static_cast<std::size_t>(left + x)] != 0;
      out[left + x] = on != ((inverse >> (kCellWidth - 1 - x) & 1) != 0) ? ink : inks_[0];
    }
  }
}

emu::VideoView Video::view() const {
  emu::VideoView view;
  view.pixels = picture_.data();
  view.width = view.pitch = kWidth;
  view.height = kHeight;
  // Its graphics make round circles: their dots are square.
  view.virtual_width = kWidth / kGraphicsDot;
  view.virtual_height = kHeight;
  return view;
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    archive.sync_array("text", std::span(text_));
    archive.sync_array("graphics", std::span(graphics_));
    archive.sync_array("registers", std::span(registers_));
    archive.sync("status", status_);
    archive.sync("latch", latch_);
  });
}

} // namespace vitrine::cores::hp150

// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) Curt Coder
// Derived from: MAME @ db241df3f0
//               src/mame/luxor/abc80x_v.cpp (the character formats, attributes and dot colours of each model)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/abc800/video.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::abc800 {
namespace {

constexpr std::uint32_t kBlack = 0xFF000000U;
constexpr std::array<std::uint32_t, 8> kColours = {0xFF000000U, 0xFFFF0000U, 0xFF00FF00U, 0xFFFFFF00U,
                                                   0xFF0000FFU, 0xFFFF00FFU, 0xFF00FFFFU, 0xFFFFFFFFU};
constexpr std::uint8_t kWhite = 7;

// The visible part of a line begins so long after the horizontal sync does, and the picture's first line after the
// vertical one.
constexpr int kBackPorchCells = 20;
constexpr int kBackPorchLines = 20;

// The ABC 800 C's frame, which it counts itself: the places of its syncs are the ABC 800 M's.
constexpr int kOwnLines = 313;
constexpr int kOwnRows = 24;
constexpr int kOwnRowLines = 10;
constexpr int kOwnDisplayLines = kOwnRows * kOwnRowLines;
constexpr int kOwnDisplayCells = 80;
constexpr int kOwnHorizontalSync = 100;
constexpr int kOwnHorizontalSyncEnd = 109;
constexpr int kOwnVerticalSync = 270;
constexpr int kOwnVerticalSyncEnd = 286;
constexpr int kTeletextDelayCells = 4; // two characters inside the chip

// How many cells after its address a character is on the screen.
constexpr int kDelay802 = 3;
constexpr int kDelay806 = 4;

constexpr int kDotLines = 240;
constexpr int kDotBytes800 = 64;
constexpr int kDotBytes806 = 128;
// The dots' first column: under the first character, or on the ABC 806 where 512 of them lie round 80 characters.
constexpr int kDotsLeft800C = 72;
constexpr int kDotsLeft800M = 48;
constexpr int kDotsLeft806 = 51;

constexpr std::uint8_t kTextOff = 0x80;     // in the ABC 800's selection
constexpr std::uint8_t kTransparent = 0x08; // in HRU II

constexpr std::uint8_t kTeletextCursor = 0x80; // BASIC marks the ABC 800 C's cursor so, as on the ABC 80
constexpr std::uint8_t kCursorRow = 0x0F;      // of every character of the ABC 802 and 806: all lit
constexpr std::uint8_t kBlankRow = 0x0E;
constexpr std::uint8_t kAllDots = 0x3F;
constexpr int kWideSize = 3;
constexpr int kFlashFields = 33;

// The ABC 802's character generator and codes
constexpr std::uint8_t kInverse = 0x80;
constexpr std::uint8_t kAttribute = 0x80;
constexpr std::uint8_t kAttributeOn = 0x40;
constexpr int kGraphics = 0x800;

// Three dots drawn as six.
std::uint8_t doubled(int dots) {
  std::uint8_t wide = 0;
  for (int dot = 0; dot < 3; ++dot) {
    if (((dots >> dot) & 1) != 0) {
      wide = static_cast<std::uint8_t>(wide | (3 << (2 * dot)));
    }
  }
  return wide;
}

} // namespace

Video::Video(Model model, Roms roms, std::span<const std::uint8_t> dots)
    : model_(model), roms_(std::move(roms)), dots_(dots),
      teletext_(model == Model::Abc800C ? devices::Saa5050(roms_.characters) : devices::Saa5050()),
      rows_per_line_(model == Model::Abc800C ? 2 : 1) {
  const std::size_t size = static_cast<std::size_t>(kWidth) * static_cast<std::size_t>(height());
  for (auto& picture : pictures_) {
    picture.assign(size, 0);
  }
  pixels_.assign(size, kBlack);
}

void Video::power_on() {
  character_memory_.fill(0);
  attribute_memory_.fill(0);
  crtc_.hard_reset();
  dot_offset_ = 0;
  dot_selection_ = 0;
  dot_colours_.fill(0);
  columns_80_ = true;
  text_off_ = false;
  sync_delay_ = 0;
}

void Video::run_to(std::int64_t cycle) {
  const std::int64_t cells = cycle * 2 / 3;
  while (cells_done_ < cells) {
    ++cells_done_;
    next_cell();
  }
}

// ---- the beam ----

Video::Signals Video::signals() const {
  if (model_ != Model::Abc800C) {
    return {crtc_.vma(), crtc_.ra(), crtc_.disptmg(), crtc_.cudisp(), crtc_.hsync()};
  }
  Signals now;
  const int row = own_line_ / kOwnRowLines;
  now.address = ((row & 7) * 0x80) + (own_cell_ / 2) + ((row & 8) != 0 ? 0x28 : 0) + ((row & 16) != 0 ? 0x50 : 0);
  now.row = own_line_ % kOwnRowLines;
  now.display = own_line_ < kOwnDisplayLines && own_cell_ < kOwnDisplayCells;
  now.horizontal_sync = own_cell_ >= kOwnHorizontalSync && own_cell_ < kOwnHorizontalSyncEnd;
  return now;
}

bool Video::raw_sync() const {
  if (model_ != Model::Abc800C) {
    return crtc_.vsync();
  }
  return own_line_ >= kOwnVerticalSync && own_line_ < kOwnVerticalSyncEnd;
}

void Video::next_cell() {
  const Signals now = signals();
  const bool sync = raw_sync();
  if (now.horizontal_sync && !was_horizontal_sync_) {
    end_line();
    start_line();
  }
  was_horizontal_sync_ = now.horizontal_sync;
  if (model_ != Model::Abc806 && sync && !was_vertical_sync_) {
    picture_ended_ = true;
  }
  was_vertical_sync_ = sync;

  line_displayed_ = line_displayed_ || now.display;
  switch (model_) {
  case Model::Abc800C:
    draw_teletext(now);
    break;
  case Model::Abc800M:
    draw_800m(now);
    break;
  case Model::Abc802:
    draw_802(now);
    break;
  case Model::Abc806:
    draw_806(now);
    break;
  }
  ++beam_cell_;

  if (model_ != Model::Abc800C) {
    crtc_.clock();
    return;
  }
  if (++own_cell_ == kCellsPerLine) {
    own_cell_ = 0;
    own_line_ = (own_line_ + 1) % kOwnLines;
  }
}

void Video::start_line() {
  beam_cell_ = -kBackPorchCells;
  line_displayed_ = false;
  for (auto& row : line_) {
    row.fill(0);
  }
  ink_ = kWhite;
  paper_ = 0;
  underline_ = false;
  flash_ = false;
  clear_ = false;
  graphics_ = false;
  size_ = columns_80_ ? 0 : kWideSize;
  second_half_ = false;
}

void Video::end_line() {
  if (model_ == Model::Abc806) {
    add_dots_806();
  } else if (model_ != Model::Abc802) {
    add_dots_800();
  }
  if (line_displayed_) {
    ++display_line_;
  }
  show_line();
  ++beam_line_;
  if (model_ == Model::Abc806) {
    delay_sync();
  }
  if (picture_ended_) {
    end_picture();
  }
}

// The ABC 806 puts the characters' vertical sync off by some lines, to bring them and the dots together: the dots'
// lines are counted from the end of the sync that comes out.
void Video::delay_sync() {
  dot_line_ = delayed_sync_ ? 0 : dot_line_ + 1;
  sync_history_ = (sync_history_ << 1) | (raw_sync() ? 1U : 0U);
  const bool sync = ((sync_history_ >> sync_delay_) & 1) != 0;
  picture_ended_ = sync && !delayed_sync_;
  delayed_sync_ = sync;
}

void Video::end_picture() {
  picture_ended_ = false;
  beam_line_ = -kBackPorchLines;
  display_line_ = 0;
  dot_row_ = 0;
  shown_ ^= 1;
  std::fill(pictures_[shown_ ^ 1].begin(), pictures_[shown_ ^ 1].end(), std::uint8_t{0});
  if (++flash_fields_ == kFlashFields) {
    flash_fields_ = 0;
    flash_clock_ = !flash_clock_;
  }
  if (model_ == Model::Abc800C) {
    teletext_.vsync();
  }
}

// ---- the characters ----

void Video::put(std::uint8_t dots, std::uint8_t ink, std::uint8_t paper, int delay) {
  const int left = (beam_cell_ + delay) * kCellDots;
  if (left < 0 || left + kCellDots > kWidth + kMargin) {
    return;
  }
  for (int dot = 0; dot < kCellDots; ++dot) {
    const bool lit = ((dots >> (kCellDots - 1 - dot)) & 1) != 0;
    line_[0][static_cast<std::size_t>(left + dot)] = lit ? ink : paper;
  }
}

// The character generator takes a character every two cells and gives six half-dots a cell, two characters later.
void Video::draw_teletext(const Signals& now) {
  if (own_line_ >= kOwnDisplayLines || own_cell_ >= kOwnDisplayCells + kTeletextDelayCells) {
    return;
  }
  if (own_cell_ == 0) {
    teletext_.start_of_line();
  }
  if (own_cell_ % 2 == 0) {
    const bool shown = now.display && (dot_selection_ & kTextOff) == 0;
    constexpr std::size_t kMask = 0x3FF;
    const std::uint8_t code = now.display ? character_memory_[static_cast<std::size_t>(now.address) & kMask] : ' ';
    teletext_.byte(code, shown);
    cursors_ = static_cast<std::uint8_t>((cursors_ << 1) | (shown && (code & kTeletextCursor) != 0 ? 1 : 0));
  }
  devices::Saa5050::BothRows rows = teletext_.emit_both();
  if (((cursors_ >> (kTeletextDelayCells / 2)) & 1) != 0 && !flash_clock_) {
    std::swap(rows.fg, rows.bg);
  }
  const int left = beam_cell_ * kCellDots;
  if (left >= 0 && left + kCellDots <= kWidth) {
    for (int dot = 0; dot < kCellDots; ++dot) {
      const auto x = static_cast<std::size_t>(left + dot);
      line_[0][x] = ((rows.even >> dot) & 1) != 0 ? rows.fg : rows.bg;
      line_[1][x] = ((rows.odd >> dot) & 1) != 0 ? rows.fg : rows.bg;
    }
  }
  if (own_cell_ == kOwnDisplayCells + kTeletextDelayCells - 1) {
    teletext_.end_of_line();
  }
}

void Video::draw_800m(const Signals& now) {
  if (!now.display || (dot_selection_ & kTextOff) != 0) {
    return;
  }
  const int code = character_memory_[static_cast<std::size_t>(now.address) % kCharacterMemory];
  const auto place = static_cast<std::size_t>((code << 4) | (now.row & 0x0F)) % roms_.characters.size();
  put(now.cursor ? kAllDots : roms_.characters[place], kWhite, 0, 0);
}

// Codes whose picture has its top bit set are attributes for the rest of the row, and are blank themselves.
void Video::draw_802(const Signals& now) {
  if (!now.display) {
    second_half_ = false;
    return;
  }
  if (second_half_) {
    second_half_ = false;
    put(wide_dots_, kWhite, 0, kDelay802);
    return;
  }
  const std::uint8_t code = character_memory_[static_cast<std::size_t>(now.address) % kCharacterMemory];
  int row = now.cursor ? kCursorRow : now.row & 0x0F;
  if ((flash_ && flash_clock_) || clear_) {
    row = kBlankRow;
  }
  const int place = (code << 4) | (graphics_ ? kGraphics : 0) | row;
  std::uint8_t dots = roms_.characters[static_cast<std::size_t>(place) % roms_.characters.size()];
  if ((dots & kAttribute) != 0) {
    const bool on = (dots & kAttributeOn) != 0;
    switch (dots & 3) {
    case 0:
      graphics_ = on;
      break;
    case 1:
      flash_ = on;
      break;
    case 2:
      clear_ = on;
      break;
    default:
      break;
    }
    dots = 0;
  } else if ((code & kInverse) != 0) {
    dots = static_cast<std::uint8_t>(~dots);
  }
  dots &= kAllDots;
  if (columns_80_) {
    put(dots, kWhite, 0, kDelay802);
    return;
  }
  put(doubled(dots >> 3), kWhite, 0, kDelay802);
  wide_dots_ = doubled(dots & 7);
  second_half_ = true;
}

// An attribute is the ink, the paper, underlining and flashing. One whose ink is its paper is a command instead.
void Video::read_attribute_806(int address) {
  const auto at = [this](int place) { return attribute_memory_[static_cast<std::size_t>(place) % kCharacterMemory]; };
  const auto take = [this](std::uint8_t attribute) {
    ink_ = attribute & 7;
    paper_ = (attribute >> 3) & 7;
    underline_ = (attribute & 0x40) != 0;
    flash_ = (attribute & 0x80) != 0;
  };
  const std::uint8_t attribute = at(address);
  if ((attribute & 7) != ((attribute >> 3) & 7)) {
    take(attribute);
    size_ = columns_80_ ? 0 : kWideSize;
    return;
  }
  constexpr int kBlank = 2;
  constexpr int kDoubleWidth = 3;
  switch (attribute >> 6) {
  case kBlank:
    take(0);
    break;
  case kDoubleWidth:
    size_ = attribute & 3;
    if (const std::uint8_t next = at(address + 1); next != 0) {
      take(next);
    }
    break;
  default: // as before
    break;
  }
}

void Video::draw_806(const Signals& now) {
  if (!now.display) {
    second_half_ = false;
    return;
  }
  if (second_half_) {
    second_half_ = false;
    put(wide_dots_, wide_ink_, wide_paper_, kDelay806);
    return;
  }
  read_attribute_806(now.address);
  if (text_off_) {
    return;
  }
  int row = kCursorRow;
  if (!now.cursor) {
    const int place =
        (size_ << 7) | (flash_ ? 0x40 : 0) | (flash_clock_ ? 0x20 : 0) | (underline_ ? 0x10 : 0) | (now.row & 0x0F);
    row = roms_.rows[static_cast<std::size_t>(place) % roms_.rows.size()] & 0x0F;
  }
  const int code = character_memory_[static_cast<std::size_t>(now.address) % kCharacterMemory];
  const auto place = static_cast<std::size_t>((code << 4) | row) % roms_.characters.size();
  const std::uint8_t dots = roms_.characters[place];
  if (size_ == 0) {
    put(dots, ink_, paper_, kDelay806);
    return;
  }
  put(doubled((dots >> 3) & 7), ink_, paper_, kDelay806);
  wide_dots_ = doubled(dots & 7);
  wide_ink_ = ink_;
  wide_paper_ = paper_;
  second_half_ = true;
}

// ---- the dots ----

// A dot shows where the characters leave the picture black, or over them.
void Video::add_dot(int x, std::uint8_t colour, bool over) {
  if (x < 0 || x >= kWidth) {
    return;
  }
  for (auto& row : line_) {
    std::uint8_t& place = row[static_cast<std::size_t>(x)];
    if (over || place == 0) {
      place = colour;
    }
  }
}

void Video::add_dots_800() {
  const int row = display_line_ - dot_offset_;
  if (!line_displayed_ || row < 0 || row >= kDotLines) {
    return;
  }
  const bool colours = model_ == Model::Abc800C;
  const std::size_t selection = static_cast<std::size_t>(dot_selection_ & 0x7F) << 2;
  int x = colours ? kDotsLeft800C : kDotsLeft800M;
  for (int column = 0; column < kDotBytes800; ++column) {
    const std::uint8_t data = dots_[static_cast<std::size_t>(row * kDotBytes800 + column)];
    for (int shift = 6; shift >= 0; shift -= 2) {
      const std::uint8_t entry = roms_.dot_colours[selection | static_cast<std::size_t>((data >> shift) & 3)];
      const auto colour = static_cast<std::uint8_t>(entry & 7);
      if (colour != 0) {
        const bool over = colours && (entry & kTransparent) == 0;
        add_dot(x, colours ? colour : kWhite, over);
        add_dot(x + 1, colours ? colour : kWhite, over);
      }
      x += 2;
    }
  }
}

void Video::add_dots_806() {
  if (static_cast<std::size_t>(dot_line_) >= roms_.dot_lines.size() ||
      (roms_.dot_lines[static_cast<std::size_t>(dot_line_)] & 1) == 0) {
    return;
  }
  const std::size_t page = static_cast<std::size_t>(dot_offset_ & 0x0F) << 15;
  int x = kDotsLeft806;
  for (int column = 0; column < kDotBytes806; ++column) {
    const std::size_t place = page + static_cast<std::size_t>(dot_row_ * kDotBytes806 + column);
    const std::uint8_t data = dots_[place % dots_.size()];
    // Half a byte chooses a register, which holds two dots.
    for (const int pair : {dot_colours_[data >> 4], dot_colours_[data & 0x0F]}) {
      for (const int dot : {pair >> 4, pair & 0x0F}) {
        add_dot(x, static_cast<std::uint8_t>(dot & 7), (dot & 8) != 0);
        ++x;
      }
    }
  }
  ++dot_row_;
}

void Video::show_line() {
  if (beam_line_ < 0 || beam_line_ >= kLines) {
    return;
  }
  std::uint8_t* out = pictures_[shown_ ^ 1].data() + static_cast<std::ptrdiff_t>(beam_line_) * rows_per_line_ * kWidth;
  for (int row = 0; row < rows_per_line_; ++row) {
    const auto& dots = line_[static_cast<std::size_t>(row)];
    out = std::copy_n(dots.begin(), kWidth, out);
  }
}

void Video::set_colour(std::uint32_t colour) {
  colour_ = colour;
  show();
}

void Video::show() {
  const bool colours = model_ == Model::Abc800C || model_ == Model::Abc806;
  std::array<std::uint32_t, 8> palette = kColours;
  if (!colours) {
    palette.fill(colour_);
    palette[0] = kBlack;
  }
  std::ranges::transform(pictures_[shown_], pixels_.begin(), [&](std::uint8_t colour) { return palette[colour & 7]; });
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    archive.sync_array("characters", std::span(character_memory_));
    archive.sync_array("attributes", std::span(attribute_memory_));
    crtc_.sync_state(archive);
    teletext_.sync_state(archive);
    archive.sync("dot_offset", dot_offset_);
    archive.sync("dot_selection", dot_selection_);
    archive.sync_array("dot_colours", std::span(dot_colours_));
    archive.sync("columns_80", columns_80_);
    archive.sync("text_off", text_off_);
    archive.sync("sync_delay", sync_delay_);
    archive.sync("cells_done", cells_done_);
    archive.sync("own_cell", own_cell_);
    archive.sync("own_line", own_line_);
    archive.sync("was_horizontal_sync", was_horizontal_sync_);
    archive.sync("was_vertical_sync", was_vertical_sync_);
    archive.sync("picture_ended", picture_ended_);
    archive.sync("beam_cell", beam_cell_);
    archive.sync("beam_line", beam_line_);
    archive.sync("line_displayed", line_displayed_);
    archive.sync("display_line", display_line_);
    archive.sync("dot_row", dot_row_);
    archive.sync("ink", ink_);
    archive.sync("paper", paper_);
    archive.sync("underline", underline_);
    archive.sync("flash", flash_);
    archive.sync("clear", clear_);
    archive.sync("graphics", graphics_);
    archive.sync("size", size_);
    archive.sync("second_half", second_half_);
    archive.sync("wide_dots", wide_dots_);
    archive.sync("wide_ink", wide_ink_);
    archive.sync("wide_paper", wide_paper_);
    archive.sync("cursors", cursors_);
    archive.sync("flash_clock", flash_clock_);
    archive.sync("flash_fields", flash_fields_);
    archive.sync("sync_history", sync_history_);
    archive.sync("delayed_sync", delayed_sync_);
    archive.sync("dot_line", dot_line_);
    // The picture in the making: the frames after a load show what was drawn before it.
    for (std::size_t row = 0; row < line_.size(); ++row) {
      archive.sync_array(row == 0 ? "line_0" : "line_1", std::span(line_[row]));
    }
    archive.sync("shown", shown_);
    archive.sync_vector("picture_0", pictures_[0]);
    archive.sync_vector("picture_1", pictures_[1]);
  });
  show();
}

} // namespace vitrine::cores::abc800

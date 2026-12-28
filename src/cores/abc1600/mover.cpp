// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/luxor/abc1600_v.cpp (BSD-3-Clause, Curt Coder), for the mover's registers, the order of
// its steps, how its three PROMs are addressed and how the 6845's address reaches the video memory
// Modifications: written anew as a part of Vitrine's; a move is done at once and only its length is timed

#include "cores/abc1600/mover.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::abc1600 {

namespace {

// the flag register
constexpr std::uint8_t kKeepPlace = 0x01;    // L/P: the destination is not moved on after a move
constexpr std::uint8_t kBlank = 0x02;
constexpr std::uint8_t kDotsInverted = 0x04; // PIX POL
constexpr std::uint8_t kHoldSourceY = 0x10;
constexpr std::uint8_t kHoldSourceX = 0x20;
constexpr std::uint8_t kComplement = 0x40;
constexpr std::uint8_t kReplace = 0x80; // the processor's bytes are the mask and not the data

constexpr std::uint32_t kLineWords = 64;
constexpr std::uint32_t kWordInLine = kLineWords - 1;
constexpr std::uint32_t kLines = 0x1000;
constexpr std::uint32_t kAddressBits = 0x3FFFF;
constexpr std::uint32_t kMemoryBytes = 0x7FFFE; // of the processor's addresses

// the 6845's registers
constexpr std::size_t kColumnsShown = 1;
constexpr std::size_t kSyncWidths = 3;
constexpr std::size_t kRowsShown = 6;
constexpr std::size_t kSyncRow = 7;
constexpr std::size_t kMode = 8;
constexpr std::size_t kRowLines = 9;
constexpr std::size_t kStartHigh = 12;
constexpr std::size_t kStartLow = 13;
constexpr std::uint8_t kRowColumn = 0x04; // the address is a row and a column, not a count
constexpr std::uint8_t kUpdateReady = 0x80;
constexpr std::uint8_t kVerticalBlank = 0x20;

// the status
constexpr std::uint8_t kLandscape = 0x02;
constexpr std::uint8_t kVerticalSync = 0x40;
constexpr std::uint8_t kBusy = 0x80;

// How long a word of a move takes, in the machine's 8 MHz cycles. The board's sequencer gives the mover the memory
// between the picture's own fetches, about one word in each window of 32 dots (half a microsecond) outside the picture
// and every other one inside it.
constexpr std::int64_t kWordCycles = 6;
constexpr std::int64_t kBusyAfter = 2 * kWordCycles;

} // namespace

Mover::Mover(Roms roms, std::size_t words)
    : roms_(std::move(roms)), memory_(words * 2), word_mask_(static_cast<std::uint32_t>(words - 1)) {}

void Mover::power_on() {
  std::ranges::fill(memory_, std::uint8_t{0});
  crtc_ = {};
  crtc_address_ = 0;
  mover_table_ = {};
  display_table_ = {};
  flags_ = 0;
  data_ = 0;
  cpu_mask_ = 0;
  x_size_ = y_size_ = x_to_ = y_to_ = x_from_ = 0;
  up_x_ = up_y_ = false;
  from_ = to_ = 0;
  last_ = 0;
  reset();
}

void Mover::reset() {
  clocks_off_ = true;
  display_on_ = false;
  start_waits_ = false;
  active_ = false;
  moving_until_ = 0;
  busy_until_ = 0;
}

std::uint16_t Mover::word(std::uint32_t address) const {
  const std::size_t place = static_cast<std::size_t>(address & word_mask_) * 2;
  return static_cast<std::uint16_t>((memory_[place] << 8) | memory_[place + 1]);
}

void Mover::put_word(std::uint32_t address, std::uint16_t value, std::uint16_t mask) {
  const std::size_t place = static_cast<std::size_t>(address & word_mask_) * 2;
  const auto kept = static_cast<std::uint16_t>(word(address) & ~mask);
  const auto joined = static_cast<std::uint16_t>((value & mask) | kept);
  memory_[place] = static_cast<std::uint8_t>(joined >> 8);
  memory_[place + 1] = static_cast<std::uint8_t>(joined & 0xFF);
}

std::uint8_t Mover::read_memory(std::uint32_t offset) const {
  const std::uint16_t value = word((offset & kMemoryBytes) >> 1);
  return static_cast<std::uint8_t>((offset & 1) != 0 ? value & 0xFF : value >> 8);
}

// A byte from the processor goes to the data register, or with the "replace" flag to the mask; then the word is
// written through the mask's half of that byte.
void Mover::write_memory(std::uint32_t offset, std::uint8_t value) {
  const bool low = (offset & 1) != 0;
  std::uint16_t& target = flag(kReplace) ? cpu_mask_ : data_;
  target = low ? static_cast<std::uint16_t>((target & 0xFF00) | value)
               : static_cast<std::uint16_t>((value << 8) | (target & 0x00FF));
  put_word((offset & kMemoryBytes) >> 1, data_, static_cast<std::uint16_t>(cpu_mask_ & (low ? 0x00FF : 0xFF00)));
}

std::uint8_t Mover::read_status(std::int64_t now, bool sync, bool landscape) const {
  return static_cast<std::uint8_t>((landscape ? kLandscape : 0) | (sync ? kVerticalSync : 0) |
                                   (now < busy_until_ ? kBusy : 0));
}

void Mover::write_sizes(int reg, std::uint8_t value) {
  switch (reg & 7) {
  case 0:
    x_size_ = static_cast<std::uint16_t>(((value & 0x03) << 8) | (x_size_ & 0xFF));
    up_y_ = (value & 0x04) != 0;
    up_x_ = (value & 0x08) != 0;
    break;
  case 1:
    x_size_ = static_cast<std::uint16_t>((x_size_ & 0x300) | value);
    break;
  case 2:
    y_size_ = static_cast<std::uint16_t>(((value & 0x0F) << 8) | (y_size_ & 0xFF));
    break;
  case 3:
    y_size_ = static_cast<std::uint16_t>((y_size_ & 0xF00) | value);
    break;
  case 4:
    x_to_ = static_cast<std::uint16_t>(((value & 0x03) << 8) | (x_to_ & 0xFF));
    to_ = (to_ & 0x3FFCF) | (static_cast<std::uint32_t>(value & 0x03) << 4);
    break;
  case 5:
    x_to_ = static_cast<std::uint16_t>((x_to_ & 0x300) | value);
    to_ = (to_ & 0x3FFF0) | (value >> 4);
    break;
  case 6:
    y_to_ = static_cast<std::uint16_t>(((value & 0x0F) << 8) | (y_to_ & 0xFF));
    to_ = (static_cast<std::uint32_t>(value & 0x0F) << 14) | (to_ & 0x3FFF);
    break;
  default:
    y_to_ = static_cast<std::uint16_t>((y_to_ & 0xF00) | value);
    to_ = (to_ & 0x3C03F) | (static_cast<std::uint32_t>(value) << 6);
    break;
  }
}

void Mover::write_source(std::uint32_t offset, std::uint8_t value, std::int64_t now) {
  const std::size_t entry = (offset >> 4) & 0x0F;
  switch (offset & 7) {
  case 0:
    x_from_ = static_cast<std::uint16_t>(((value & 0x03) << 8) | (x_from_ & 0xFF));
    from_ = (from_ & 0x3FFCF) | (static_cast<std::uint32_t>(value & 0x03) << 4);
    break;
  case 1:
    x_from_ = static_cast<std::uint16_t>((x_from_ & 0x300) | value);
    from_ = (from_ & 0x3FFF0) | (value >> 4);
    break;
  case 2:
    from_ = (static_cast<std::uint32_t>(value & 0x0F) << 14) | (from_ & 0x3FFF);
    break;
  case 3: // the last byte of the source: the move starts
    from_ = (from_ & 0x3C03F) | (static_cast<std::uint32_t>(value) << 6);
    if (clocks_off_) {
      start_waits_ = true;
    } else {
      start(now);
    }
    break;
  case 5:
    if (clocks_off_) {
      mover_table_[entry] = value;
    }
    break;
  case 7:
    if (clocks_off_) {
      display_table_[entry] = value;
    }
    break;
  default:
    break;
  }
}

void Mover::write_control(int reg, std::uint8_t value, std::int64_t now) {
  switch (reg & 7) {
  case 0: { // the other register than the memory's own writes reach
    std::uint16_t& target = flag(kReplace) ? data_ : cpu_mask_;
    target = static_cast<std::uint16_t>((value << 8) | (target & 0x00FF));
    break;
  }
  case 1: {
    std::uint16_t& target = flag(kReplace) ? data_ : cpu_mask_;
    target = static_cast<std::uint16_t>((target & 0xFF00) | value);
    break;
  }
  case 2:
    if (clocks_off_) {
      clocks_off_ = false;
      if (start_waits_) {
        start(now);
      }
    }
    break;
  case 3:
    flags_ = value;
    break;
  case 4:
    display_on_ = true;
    break;
  default:
    break;
  }
}

std::uint16_t Mover::rotate(std::uint16_t value) const {
  const int by = shift_ & 0x0F;
  return by == 0 ? value : static_cast<std::uint16_t>((value << by) | (value >> (16 - by)));
}

// The word mixer: the rotated word where DRMSK says so, the one before it elsewhere.
std::uint16_t Mover::mix(std::uint16_t rotated) {
  const std::size_t address = (up_x_ ? 0x10U : 0U) | (shift_ & 0x0FU);
  const auto join = static_cast<std::uint16_t>((roms_.join_high[address] << 8) | roms_.join_low[address]);
  auto mixed = static_cast<std::uint16_t>((rotated & join) | (last_ & ~join));
  if (flag(kComplement)) {
    mixed = static_cast<std::uint16_t>(~mixed);
  }
  last_ = rotated;
  return mixed;
}

std::uint16_t Mover::write_mask() const {
  const std::size_t address = (not_last_ ? 0x800U : 0U) | (first_done_ ? 0x400U : 0U) |
                              (!not_last_ && !first_done_ ? 0x200U : 0U) | (up_x_ ? 0x100U : 0U) |
                              ((x_size_ & 0x0FU) << 4) | (x_to_ & 0x0FU);
  return static_cast<std::uint16_t>(~((roms_.mask_high[address] << 8) | roms_.mask_low[address]));
}

void Mover::start(std::int64_t now) {
  start_waits_ = false;
  const std::size_t info =
      (up_x_ ? 0x100U : 0U) | (static_cast<std::size_t>(x_to_ & 0x0F) << 4) | (x_from_ & 0x0FU);
  shift_ = roms_.shift[info] & 0x0F;
  read_ahead_ = (roms_.shift[info] & 0x20) != 0;
  more_lines_ = true;
  y_start_ = static_cast<std::uint16_t>(to_ >> 6);
  line_start_ = true;
  active_ = true;

  const std::uint32_t first_word = (x_to_ >> 4) & kWordInLine;
  const std::uint32_t last_word = ((x_to_ + x_size_) >> 4) & kWordInLine;
  const std::uint32_t last_line = (y_start_ + y_size_) & (kLines - 1);
  const std::int64_t words = ((up_x_ ? last_word - first_word : first_word - last_word) & kWordInLine) + 1;
  const std::int64_t lines = ((up_y_ ? last_line - y_start_ : y_start_ - last_line) & (kLines - 1)) + 1;
  const std::int64_t periods = lines * (words + (read_ahead_ ? 1 : 0));

  // Every move ends: the counters wrap within a line and within the lines, and one of each matches.
  while (active_) {
    step();
  }
  if (!flag(kKeepPlace)) { // the destination moves on past what was written, for the next character
    const std::uint32_t sum = static_cast<std::uint32_t>(x_to_) + x_size_ + 1;
    x_to_ = static_cast<std::uint16_t>(sum & 0x3FF);
    to_ = ((static_cast<std::uint32_t>(y_to_) << 6) | (sum >> 4)) & kAddressBits;
  }
  moving_until_ = std::max(now, moving_until_) + periods * kWordCycles;
  busy_until_ = moving_until_ + kBusyAfter;
}

// One word of a move.
void Mover::step() {
  const auto step_x = [this](std::uint32_t& address, bool held) {
    if (!held) {
      const std::uint32_t x = (address + (up_x_ ? 1U : kWordInLine)) & kWordInLine;
      address = (address & ~kWordInLine) | x;
    }
  };
  const auto step_y = [this](std::uint32_t& address, bool held) {
    if (!held) {
      const std::uint32_t y = ((address >> 6) + (up_y_ ? 1U : kLines - 1)) & (kLines - 1);
      address = (y << 6) | (address & kWordInLine);
    }
  };

  if (line_start_) {
    line_start_ = false;
    if ((to_ >> 6) == ((static_cast<std::uint32_t>(y_start_) + y_size_) & (kLines - 1))) {
      more_lines_ = false;
    }
    from_ = (from_ & ~kWordInLine) | ((x_from_ >> 4) & kWordInLine);
    to_ = (to_ & ~kWordInLine) | ((x_to_ >> 4) & kWordInLine);
    more_words_ = true;
    first_done_ = false;
    if (read_ahead_) { // a word is read before the first is written
      (void)mix(rotate(word(from_)));
      step_x(from_, flag(kHoldSourceX));
      return;
    }
  }

  if ((to_ & kWordInLine) == (((x_to_ + x_size_) >> 4) & kWordInLine)) {
    more_words_ = false;
  }
  not_last_ = more_words_;
  const std::uint16_t mixed = mix(rotate(word(from_)));
  put_word(to_, mixed, write_mask());
  step_x(from_, flag(kHoldSourceX));
  step_x(to_, false);
  first_done_ = true;
  if (!more_words_) {
    step_y(from_, flag(kHoldSourceY));
    step_y(to_, false);
    if (more_lines_) {
      line_start_ = true;
    } else {
      active_ = false;
    }
  }
}

std::uint8_t Mover::read_crtc(bool data, bool blank) const {
  if (!data) {
    return static_cast<std::uint8_t>(kUpdateReady | (blank ? kVerticalBlank : 0));
  }
  return crtc_address_ >= 14 && crtc_address_ < crtc_.size() ? crtc_[crtc_address_] : std::uint8_t{0};
}

void Mover::write_crtc(bool data, std::uint8_t value) {
  if (!data) {
    crtc_address_ = value & 0x1F;
  } else if (crtc_address_ < crtc_.size()) {
    crtc_[crtc_address_] = value;
  }
}

bool Mover::vertical_blank(int line) const {
  return line >= crtc_[kRowsShown] * ((crtc_[kRowLines] & 0x1F) + 1);
}

bool Mover::vertical_sync(int line) const {
  const int first = crtc_[kSyncRow] * ((crtc_[kRowLines] & 0x1F) + 1);
  const int width = (crtc_[kSyncWidths] >> 4) != 0 ? crtc_[kSyncWidths] >> 4 : 16;
  return line >= first && line < first + width;
}

// A line of the picture is the 6845's row and line in it; of its address the row's part chooses 16 lines of the memory
// and the column's the words in them, four to every two characters.
void Mover::draw(std::span<std::uint32_t> picture, std::uint32_t lit, std::uint32_t dark) const {
  std::ranges::fill(picture, dark);
  if (!display_on_ || flag(kBlank)) {
    return;
  }
  const int row_lines = (crtc_[kRowLines] & 0x1F) + 1;
  const int rows = crtc_[kRowsShown] & 0x7F;
  const int columns = crtc_[kColumnsShown];
  const int width = std::min(((columns + 1) / 2) * 64, kWidth);
  const bool row_column = (crtc_[kMode] & kRowColumn) != 0;
  const std::uint32_t start = ((static_cast<std::uint32_t>(crtc_[kStartHigh]) << 8) | crtc_[kStartLow]) & 0x3FFF;
  const std::uint16_t polarity = flag(kDotsInverted) ? 0xFFFF : 0;
  for (int y = 0; y < kHeight; ++y) {
    const int row = y / row_lines;
    if (row >= rows) {
      break;
    }
    const std::uint32_t line = static_cast<std::uint32_t>(y % row_lines) & 0x0F;
    const std::uint32_t address =
        (start + static_cast<std::uint32_t>(row) * (row_column ? 0x100U : static_cast<std::uint32_t>(columns))) &
        0x3FFF;
    std::uint32_t* out = &picture[static_cast<std::size_t>(y) * kWidth];
    for (int x = 0; x < width; x += 16) {
      const std::uint32_t column = ((address & 0xFF) + static_cast<std::uint32_t>(x / 64) * 2) & 0xFF;
      const std::uint32_t place =
          ((address >> 8) << 10) | (line << 6) | ((column << 1) & 0x3C) | (static_cast<std::uint32_t>(x / 16) & 3);
      const auto dots = static_cast<std::uint16_t>(word(place) ^ polarity);
      if (dots == 0) {
        continue;
      }
      for (int dot = 0; dot < 16; ++dot) {
        if ((dots & (0x8000 >> dot)) != 0) {
          out[x + dot] = lit;
        }
      }
    }
  }
}

void Mover::sync_state(emu::StateArchive& archive) {
  archive.section("mover", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync_array("crtc", std::span(crtc_));
    archive.sync("crtc_address", crtc_address_);
    archive.sync_array("mover_table", std::span(mover_table_));
    archive.sync_array("display_table", std::span(display_table_));
    archive.sync("clocks_off", clocks_off_);
    archive.sync("display_on", display_on_);
    archive.sync("start_waits", start_waits_);
    archive.sync("flags", flags_);
    archive.sync("data", data_);
    archive.sync("cpu_mask", cpu_mask_);
    archive.sync("x_size", x_size_);
    archive.sync("y_size", y_size_);
    archive.sync("x_to", x_to_);
    archive.sync("y_to", y_to_);
    archive.sync("x_from", x_from_);
    archive.sync("up_x", up_x_);
    archive.sync("up_y", up_y_);
    archive.sync("from", from_);
    archive.sync("to", to_);
    archive.sync("last", last_);
    archive.sync("shift", shift_);
    archive.sync("read_ahead", read_ahead_);
    archive.sync("moving_until", moving_until_);
    archive.sync("busy_until", busy_until_);
  });
}

} // namespace vitrine::cores::abc1600

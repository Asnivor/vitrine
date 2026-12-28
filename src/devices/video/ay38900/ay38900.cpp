// SPDX-License-Identifier: MIT AND BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// copyright-holders:Nathan Woods, Frank Palazzolo
// Derived from: BizHawk @ b30494f03b src/BizHawk.Emulation.Cores/Consoles/Intellivision/STIC.cs
// Derived from: MAME @ db241df3f0 src/mame/mattel/stic.cpp, stic.h, intv_m.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew.

#include "devices/video/ay38900/ay38900.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

// Black, blue, red, tan, dark green, green, yellow and white; grey, cyan, orange, brown, pink, light blue, yellow
// green and purple.
constexpr std::array<std::uint32_t, 16> kColours = {
    0xFF000000u, 0xFF002DFFu, 0xFFFF3D10u, 0xFFC9CFABu, 0xFF386B3Fu, 0xFF00A756u, 0xFFFAEA50u, 0xFFFFFCFFu,
    0xFFBDACC8u, 0xFF24B8FFu, 0xFFFFB41Fu, 0xFF546E00u, 0xFFFF4E57u, 0xFFA496FFu, 0xFF75CC80u, 0xFFB51A58u};

// ---- the registers ----
constexpr std::size_t kPlaceX = 0x00;
constexpr std::size_t kPlaceY = 0x08;
constexpr std::size_t kLook = 0x10;
constexpr std::size_t kInteractions = 0x18;
constexpr std::size_t kDisplay = 0x20;
constexpr std::size_t kMode = 0x21;
constexpr std::size_t kStack = 0x28;
constexpr std::size_t kStackSize = 4;
constexpr std::size_t kBorder = 0x2C;
constexpr std::size_t kColumnDelay = 0x30;
constexpr std::size_t kCover = 0x32;

constexpr std::uint16_t kInteracts = 0x100;
constexpr std::uint16_t kVisible = 0x200;
constexpr std::uint16_t kTwiceWide = 0x400;
constexpr std::uint16_t kTwoCards = 0x80;
constexpr std::uint16_t kTwiceHigh = 0x100;
constexpr std::uint16_t kFourTimesHigh = 0x200;
constexpr std::uint16_t kFlipX = 0x400;
constexpr std::uint16_t kFlipY = 0x800;
constexpr std::uint16_t kGram = 0x800;     // in an object's look and in a card
constexpr std::uint16_t kPastel = 0x1000;  // the colour's fourth bit
constexpr std::uint16_t kBehind = 0x2000;  // an object, behind the cards' foreground
constexpr std::uint16_t kAdvance = 0x2000; // a card, to the stack's next colour

constexpr std::size_t kGramCards = 0x3F;

constexpr int kShown = 159; // the last of the 160 dots isn't
constexpr int kMarginLeft = 13;
constexpr int kMarginTop = 24;

constexpr bool set(std::uint16_t value, std::uint16_t bit) { return (value & bit) != 0; }

} // namespace

// The chip has 14 lines of data, and the bits that a register lacks read as ones.
std::uint16_t Ay38900::kept(std::size_t index, std::uint16_t value) {
  const auto bits = [value](std::uint16_t mask) {
    return static_cast<std::uint16_t>((value & mask) | (0x3FFF & ~mask));
  };
  if (index < kPlaceY) {
    return bits(0x7FF);
  }
  if (index < kLook) {
    return bits(0xFFF);
  }
  if (index < kInteractions) {
    return bits(0x3FFF);
  }
  if (index < kDisplay) {
    // never with itself
    return static_cast<std::uint16_t>(bits(0x3FF) & ~(1u << (index - kInteractions)));
  }
  if (index >= kStack && index <= kBorder) {
    return bits(0xF);
  }
  if (index == kColumnDelay || index == kRowDelay) {
    return bits(7);
  }
  return index == kCover ? bits(3) : bits(0);
}

void Ay38900::power_on() {
  gram_.fill(0);
  cards_.fill(0);
  two_colour_ = false;
  reset();
  pixels_.fill(kColours[0]);
}

void Ay38900::reset() {
  for (std::size_t index = 0; index < kRegisters; ++index) {
    registers_[index] = kept(index, 0);
  }
  interrupt_ = false;
  registers_open_ = true;
  shapes_open_ = true;
  wanted_ = false;
  displays_ = false;
}

// ---- the frame ----

void Ay38900::begin_blanking() {
  interrupt_ = true;
  registers_open_ = true;
  shapes_open_ = true;
  displays_ = false;
  wanted_ = false;
}

// Without a picture to make, the chip leaves its bus to the processor.
void Ay38900::close_registers() {
  interrupt_ = false;
  registers_open_ = !wanted_;
}

bool Ay38900::begin_display() {
  displays_ = wanted_;
  shapes_open_ = !displays_;
  return displays_;
}

void Ay38900::fetch_row(std::size_t row, std::span<const std::uint16_t, kColumns> cards) {
  std::ranges::copy(cards, cards_.begin() + static_cast<std::ptrdiff_t>(row * kColumns));
}

void Ay38900::end_display() {
  if (!displays_) {
    pixels_.fill(kColours[registers_[kBorder] & 0xF]);
    return;
  }
  contents_.fill(0);
  draw_cards();
  for (std::size_t index = kObjects; index-- > 0;) { // the first is in front
    draw_object(index);
  }
  draw_edges();
  interact();
  show();
}

// ---- the processor's side ----

std::uint16_t Ay38900::peek(std::size_t index) const { return registers_[index]; }

std::uint16_t Ay38900::read(std::size_t index) {
  if (!registers_open_) {
    return kNothing;
  }
  if (index == kMode) {
    two_colour_ = false;
  }
  return registers_[index];
}

void Ay38900::write(std::size_t index, std::uint16_t value) {
  if (!registers_open_) {
    return;
  }
  registers_[index] = kept(index, value);
  if (index == kDisplay) {
    wanted_ = true;
  } else if (index == kMode) {
    two_colour_ = true;
  }
}

// ---- the cards ----

void Ay38900::put_ground(int x, int y, std::uint8_t colour, bool solid) {
  for (int half = 0; half < 2; ++half) {
    const auto at = static_cast<std::size_t>((kFieldTop + 2 * y + half) * kFieldWidth + kFieldLeft + x);
    colours_[at] = colour;
    contents_[at] = solid ? kGround : 0;
  }
}

void Ay38900::draw_cards() {
  stack_ = 0;
  for (std::size_t row = 0; row < kRows; ++row) {
    for (std::size_t column = 0; column < kColumns; ++column) {
      const std::uint16_t card = cards_[row * kColumns + column];
      if (!two_colour_ && !set(card, kGram) && set(card, kPastel)) {
        draw_squares(column, row, card);
      } else {
        draw_card(column, row, card);
      }
    }
  }
}

void Ay38900::draw_card(std::size_t column, std::size_t row, std::uint16_t card) {
  const bool gram = set(card, kGram);
  std::size_t number = (card >> 3) & 0xFF;
  int ink = card & 7;
  int paper = 0;
  if (two_colour_) {
    number &= kGramCards; // of either memory
    paper = ((card >> 9) & 0xB) | ((card >> 11) & 4);
  } else {
    if (gram) {
      number &= kGramCards;
      ink |= set(card, kPastel) ? 8 : 0;
    }
    if (set(card, kAdvance)) {
      stack_ = (stack_ + 1) % kStackSize;
    }
    paper = registers_[kStack + stack_] & 0xF;
  }
  for (int y = 0; y < kCard; ++y) {
    const unsigned dots = shape(gram, number, static_cast<std::size_t>(y));
    for (int x = 0; x < kCard; ++x) {
      const bool solid = ((dots << x) & 0x80) != 0;
      put_ground(static_cast<int>(column) * kCard + x, static_cast<int>(row) * kCard + y,
                 static_cast<std::uint8_t>(solid ? ink : paper), solid);
    }
  }
}

// Four squares, each of the first seven colours or of the stack's, which an object doesn't touch.
void Ay38900::draw_squares(std::size_t column, std::size_t row, std::uint16_t card) {
  constexpr int kStacks = 7;
  const std::array<int, 4> colours = {card & 7, (card >> 3) & 7, (card >> 6) & 7,
                                      ((card >> 11) & 4) | ((card >> 9) & 3)};
  for (int y = 0; y < kCard; ++y) {
    for (int x = 0; x < kCard; ++x) {
      const int colour = colours[static_cast<std::size_t>((y / 4) * 2 + x / 4)];
      const bool solid = colour != kStacks;
      put_ground(static_cast<int>(column) * kCard + x, static_cast<int>(row) * kCard + y,
                 static_cast<std::uint8_t>(solid ? colour : registers_[kStack + stack_] & 0xF), solid);
    }
  }
}

// ---- the objects ----

void Ay38900::draw_object(std::size_t index) {
  const std::uint16_t across = registers_[kPlaceX + index];
  const std::uint16_t down = registers_[kPlaceY + index];
  const std::uint16_t look = registers_[kLook + index];
  const int left = across & 0xFF;
  const bool visible = set(across, kVisible);
  const bool interacts = set(across, kInteracts);
  if (left == 0 || (!visible && !interacts)) { // at 0 it is off
    return;
  }
  const int top = 2 * (down & 0x7F);
  const int wide = set(across, kTwiceWide) ? 2 : 1;
  const int high = (set(down, kTwiceHigh) ? 2 : 1) * (set(down, kFourTimesHigh) ? 4 : 1);
  const bool gram = set(look, kGram);
  const auto colour = static_cast<std::uint8_t>((look & 7) | (set(look, kPastel) ? 8 : 0));
  std::size_t card = (look >> 3) & (gram ? kGramCards : 0xFF);
  int rows = kCard;
  if (set(down, kTwoCards)) {
    card &= ~std::size_t{1};
    rows = 2 * kCard;
  }

  for (int y = 0; y < rows * high; ++y) {
    if (top + y >= kFieldHeight) {
      break;
    }
    const int row = set(down, kFlipY) ? rows - 1 - y / high : y / high;
    const unsigned dots = shape(gram, card, static_cast<std::size_t>(row));
    for (int x = 0; x < kCard * wide && left + x < kFieldWidth; ++x) {
      const int dot = x / wide;
      if (((dots >> (set(down, kFlipX) ? dot : kCard - 1 - dot)) & 1) == 0) {
        continue;
      }
      const auto at = static_cast<std::size_t>((top + y) * kFieldWidth + left + x);
      if (visible && !(set(look, kBehind) && set(contents_[at], kGround))) {
        colours_[at] = colour;
      }
      if (interacts) {
        contents_[at] = static_cast<std::uint16_t>(contents_[at] | (1u << index));
      }
    }
  }
}

// The border's innermost dots, which an object can touch. The delays move the cards and the objects under it.
void Ay38900::draw_edges() {
  const int right_delay = registers_[kColumnDelay] & 7;
  const int down_delay = 2 * row_delay();
  const std::uint16_t cover = registers_[kCover];
  const int left = (set(cover, 1) ? 2 * kCard - 1 : kCard - 1) - right_delay;
  const int right = kFieldWidth - 1 - right_delay;
  const int top = (set(cover, 2) ? 4 * kCard - 2 : 2 * kCard - 2) - down_delay;
  const int bottom = kFieldHeight - 2 - down_delay;
  const auto mark = [this](int x, int y) {
    auto& content = contents_[static_cast<std::size_t>(y * kFieldWidth + x)];
    content = static_cast<std::uint16_t>(content | kEdge);
  };
  for (int y = 0; y < kFieldHeight; ++y) {
    mark(left, y);
    mark(right, y);
  }
  for (int x = 0; x < kFieldWidth; ++x) {
    for (int half = 0; half < 2; ++half) {
      mark(x, top + half);
      mark(x, bottom + half);
    }
  }
}

// A register keeps what its object touched until the program clears it.
void Ay38900::interact() {
  for (const std::uint16_t content : contents_) {
    const unsigned objects = content & 0xFFu;
    if (objects == 0 || (content & (content - 1)) == 0) { // nothing, or one thing alone
      continue;
    }
    for (std::size_t index = 0; index < kObjects; ++index) {
      if (((objects >> index) & 1) != 0) {
        auto& kept_here = registers_[kInteractions + index];
        kept_here = static_cast<std::uint16_t>(kept_here | (content & ~(1u << index)));
      }
    }
  }
}

void Ay38900::show() {
  pixels_.fill(kColours[registers_[kBorder] & 0xF]);
  const int right_delay = registers_[kColumnDelay] & 7;
  const int down_delay = 2 * row_delay();
  const std::uint16_t cover = registers_[kCover];
  const int first_x = set(cover, 1) ? kCard : right_delay;
  const int first_y = set(cover, 2) ? 2 * kCard : down_delay;
  constexpr int kShownHalves = 2 * kCard * static_cast<int>(kRows);
  for (int y = first_y; y < kShownHalves; ++y) {
    for (int x = first_x; x < kShown; ++x) {
      const int from = (kFieldTop + y - down_delay) * kFieldWidth + kFieldLeft + x - right_delay;
      pixels_[static_cast<std::size_t>((kMarginTop + y) * kWidth + kMarginLeft + x)] =
          kColours[colours_[static_cast<std::size_t>(from)]];
    }
  }
}

void Ay38900::sync_state(emu::StateArchive& archive) {
  archive.section("AY-3-8900", 1, [&] {
    archive.sync_array("registers", std::span(registers_));
    archive.sync_array("gram", std::span(gram_));
    archive.sync_array("cards", std::span(cards_));
    archive.sync("interrupt", interrupt_);
    archive.sync("registers_open", registers_open_);
    archive.sync("shapes_open", shapes_open_);
    archive.sync("wanted", wanted_);
    archive.sync("displays", displays_);
    archive.sync("two_colour", two_colour_);
  });
}

} // namespace vitrine::devices

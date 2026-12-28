// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright 2020 Soji Yamakawa (CaptainYS, http://www.ysflight.com)
// Derived from: Tsugaru @ 778cfd6898
//               src/towns/sprite/sprite.cpp and sprite.h (the registers, the drawing and its times)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/fmtowns/sprites.h"

#include "cores/fmtowns/clock.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::fmtowns {
namespace {

constexpr int kSprites = 1024;
constexpr std::int64_t kClearTime = 32 * kMicrosecond;
constexpr std::uint32_t kPageBytes = 0x20000;
constexpr int kLineBytes = 512;
constexpr int kSize = 16;

// The third word of a sprite.
constexpr int kUseOffset = 0x8000;
constexpr int kHalfHeight = 0x0800;
constexpr int kHalfWidth = 0x0400;
// The fourth.
constexpr int kSixteenColours = 0x8000; // CTEN
constexpr int kTransparent = 0x4000;    // SPYS: the dots are drawn as ones the layer behind shows through
constexpr int kHidden = 0x2000;

} // namespace

void Sprites::reset() {
  registers_.fill(0);
  address_ = 0;
  page_ = 0;
  index_ = 0;
  next_event_ = INT64_MAX;
}

void Sprites::write_data(std::uint8_t value) {
  static constexpr std::array<std::uint8_t, 8> kBits{0xFF, 0x83, 0xFF, 0x01, 0xFF, 0x01, 0x88, 0x00};
  registers_[address_] = value & kBits[address_];
}

std::uint8_t Sprites::read_data() const {
  // The display page is written in bit 7 and read in bit 4.
  return static_cast<std::uint8_t>(address_ == kDisplayPage ? registers_[address_] >> 3 : registers_[address_]);
}

std::uint32_t Sprites::display_offset() const {
  const bool second = enabled() ? page_ == 0 : (registers_[kDisplayPage] & 0x80) != 0;
  return second ? kPageBytes : 0;
}

void Sprites::vertical_sync(std::int64_t time) {
  if (enabled() && !busy()) {
    page_ ^= 1;
    index_ = -1;
    next_event_ = time + kClearTime;
  }
}

// Once begun a page is finished, whatever happens to SPEN: Shadow of the Beast turns it off at once.
void Sprites::run_to(std::int64_t time) {
  while (time >= next_event_) {
    if (index_ < 0) {
      clear_page();
      index_ = pair(kControl0) & (kSprites - 1);
    } else {
      draw(index_);
      ++index_;
    }
    next_event_ = index_ < kSprites ? next_event_ + sprite_ticks_ : INT64_MAX;
  }
}

// The page's top two lines are what the rest is cleared to (TBIOS's sprite function 0).
void Sprites::clear_page() {
  const auto page = pages_.subspan(static_cast<std::size_t>(page_) * kPageBytes, kPageBytes);
  for (std::size_t line = 2; line < 256; line += 2) {
    std::copy_n(page.begin(), kLineBytes * 2, page.begin() + static_cast<std::ptrdiff_t>(line * kLineBytes));
  }
}

void Sprites::draw(int index) {
  const auto entry = static_cast<std::uint32_t>(index) * 8;
  const int attributes = word(entry + 4);
  const int colours = word(entry + 6);
  if ((colours & kHidden) != 0) {
    return;
  }
  int x = word(entry) & 0x1FF;
  int y = word(entry + 2) & 0x1FF;
  if ((attributes & kUseOffset) != 0) {
    x += pair(kXOffset0);
    y += pair(kYOffset0);
  }
  const bool sixteen = (colours & kSixteenColours) != 0;
  // A 32,768-colour pattern takes four 16-colour ones' room.
  const auto pattern = static_cast<std::uint32_t>(attributes & (sixteen ? 0x3FF : 0x3FC)) << 7;
  const auto palette = static_cast<std::uint32_t>(colours & 0xFFF) << 5;
  const auto through = static_cast<std::uint8_t>((colours & kTransparent) != 0 ? 0x80 : 0);
  const int turn = attributes >> 12 & 7; // bit 0 mirrors the rows, bit 1 the columns, bit 2 swaps the two
  const auto page = pages_.subspan(static_cast<std::size_t>(page_) * kPageBytes, kPageBytes);
  for (int row = 0; row < kSize; ++row) {
    for (int column = 0; column < kSize; ++column) {
      int across = (turn & 4) != 0 ? row : column;
      int down = (turn & 4) != 0 ? column : row;
      if ((turn & 2) != 0) {
        across = kSize - 1 - across;
      }
      if ((turn & 1) != 0) {
        down = kSize - 1 - down;
      }
      const int to_x = (x + ((attributes & kHalfWidth) != 0 ? across >> 1 : across)) & 0x1FF;
      const int to_y = (y + ((attributes & kHalfHeight) != 0 ? down >> 1 : down)) & 0x1FF;
      if (to_x >= 256 || to_y < 2 || to_y >= 256) {
        continue;
      }
      std::uint8_t low = 0;
      std::uint8_t high = 0;
      if (sixteen) {
        const std::uint32_t source = pattern + static_cast<std::uint32_t>(row * 8 + column / 2);
        const int dot = memory_[source % kMemoryBytes] >> ((column & 1) * 4) & 15;
        if (dot == 0) {
          continue;
        }
        const std::uint32_t colour = (palette + static_cast<std::uint32_t>(dot) * 2) % kMemoryBytes;
        low = memory_[colour];
        high = memory_[colour + 1] & 0x7F;
      } else {
        const std::uint32_t source = (pattern + static_cast<std::uint32_t>(row * 32 + column * 2)) % kMemoryBytes;
        low = memory_[source];
        high = memory_[source + 1];
        if ((high & 0x80) != 0) {
          continue;
        }
      }
      const auto to = static_cast<std::size_t>(to_y * kLineBytes + to_x * 2);
      page[to] = low;
      page[to + 1] = high | through;
    }
  }
}

void Sprites::sync_state(emu::StateArchive& archive) {
  archive.section("sprites", 1, [&] {
    archive.sync_array("registers", std::span(registers_));
    archive.sync("address", address_);
    archive.sync("page", page_);
    archive.sync("index", index_);
    archive.sync("next_event", next_event_);
  });
}

} // namespace vitrine::cores::fmtowns

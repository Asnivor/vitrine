// SPDX-License-Identifier: GPL-3.0-or-later AND MIT
// Copyright (c) 2015-2026 Lior Halphon
// Derived from: SameBoy @ ea667ad79a Core/memory.c
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// The fault of the chips before the Color: while the picture searches the OAM a row at a time, an address between
// FE00h and FEFFh on the processor's bus opens a second row, and the bits of the two mix.

#include "devices/soc/game_boy/game_boy_chip.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

constexpr unsigned kRow = 8;
constexpr unsigned kWord = 2;

constexpr unsigned most_of(unsigned a, unsigned b, unsigned c) { return (a & b) | (a & c) | (b & c); }
constexpr bool in_oam(std::uint16_t address) { return address >= 0xFE00 && address < 0xFF00; }

} // namespace

std::uint16_t GameBoyChip::oam_word(unsigned at) const {
  return static_cast<std::uint16_t>(oam_[at] | oam_[at + 1] << 8);
}
void GameBoyChip::set_oam_word(unsigned at, std::uint16_t value) {
  oam_[at] = static_cast<std::uint8_t>(value & 0xFF);
  oam_[at + 1] = static_cast<std::uint8_t>(value >> 8);
}
void GameBoyChip::copy_oam_row(unsigned from, unsigned to) {
  if (from != to) {
    std::copy_n(oam_.begin() + from, kRow, oam_.begin() + to);
  }
}

// A write, or a 16-bit register that counts or goes on the bus.
void GameBoyChip::spoil_oam(std::uint16_t address) {
  if (is_color() || !in_oam(address) || oam_row_ >= oam_.size() || oam_row_ < kRow) {
    return;
  }
  const unsigned row = oam_row_;
  const unsigned a = oam_word(row);
  const unsigned b = oam_word(row - kRow);
  const unsigned c = oam_word(row - 2 * kWord);
  const auto first = static_cast<std::uint16_t>(((a ^ c) & (b ^ c)) ^ c);
  copy_oam_row(row - kRow, row);
  set_oam_word(row, first);
}

void GameBoyChip::spoil_oam_read(std::uint16_t address) {
  if (is_color() || !in_oam(address) || oam_row_ >= oam_.size() || oam_row_ < kRow) {
    return;
  }
  const unsigned row = oam_row_;
  const bool pocket = model_ == Model::Pocket;
  const bool super2 = model_ == Model::Super2;
  const auto word = [&](unsigned back) -> unsigned { return oam_word(row - back * kWord); };
  const auto set = [&](unsigned back, unsigned value) {
    set_oam_word(row - back * kWord, static_cast<std::uint16_t>(value & 0xFFFF));
  };
  constexpr unsigned kLastRow = 0x98;
  if ((row & 0x18) == 0x10) {
    if (row < kLastRow) {
      const unsigned a = word(8);
      const unsigned b = word(4);
      const unsigned c = word(0);
      const unsigned d = word(2);
      set(4, (b & (a | c | d)) | (a & c & d));
      copy_oam_row(row - kRow, row - 2 * kRow);
    }
  } else if ((row & 0x18) == 0x00) { // what happens here differs from one console to the next
    if (row < kLastRow) {
      const unsigned a = word(0);
      const unsigned b = word(2);
      const unsigned c = word(4);
      const unsigned d = word(8);
      const unsigned e = word(16);
      unsigned result = c | (a & b & d & e);
      if (row == 0x40 && super2) {
        const unsigned f = word(7);
        const unsigned first = oam_word(0);
        result = (c & (e | d | b | (first & a))) | (b & d & e & (a | first | ~f));
      } else if (pocket || (row == 0x60 && !super2)) {
        result = (c & (a | b | d | e)) | (b & d & e);
      } else if (row == 0x40) {
        const unsigned f = word(7);
        const unsigned g = word(3);
        result = (c & (e | d | (~g & f) | b | a)) | (b & d & e);
      } else if (row == 0x20 || super2) {
        result = (c & (a | b | d | e)) | (a & b & d & e);
      }
      set(4, result);
      copy_oam_row(row - kRow, row - 4 * kRow);
      copy_oam_row(row - kRow, row - 2 * kRow);
    }
  } else {
    const unsigned mixed = word(4) | (word(0) & word(2));
    set(4, mixed);
    set(0, mixed);
  }
  copy_oam_row(row - kRow, row);
  if (row == 0x80 || (pocket && row == 0x40)) {
    copy_oam_row(row, 0);
  }
}

// A read just before the search's first row or just after its last.
void GameBoyChip::spoil_blocked_read(std::uint16_t address) {
  const unsigned at = address & 0xFFU;
  if (at >= oam_.size()) {
    return;
  }
  const unsigned row = at & 0xF8;
  if (oam_row_ == 0) {
    const auto mixed = static_cast<std::uint16_t>(oam_word(row) | (oam_word(0) & oam_word(at & 0xFE)));
    set_oam_word(row, mixed);
    copy_oam_row(row, 0);
  } else if (oam_row_ == oam_.size()) {
    constexpr unsigned kLast = 0x98;
    const unsigned target = kLast | (at & 6);
    const unsigned a = oam_word(kLast + 4);
    const unsigned b = oam_word(target);
    const unsigned c = oam_word((at & 6) == 2 ? at & 0xFE : row);
    if ((at & 6) == 6) {
      set_oam_word(target, static_cast<std::uint16_t>(b | (a & c)));
    } else if ((at & 6) != 4 && (model_ != Model::Pocket || (at & 6) == 2)) {
      set_oam_word(target, static_cast<std::uint16_t>(most_of(a, b, c)));
    } else if ((at & 6) == 0) {
      set_oam_word(target, static_cast<std::uint16_t>(b | (a & c)));
    }
    copy_oam_row(kLast, row);
  }
}

} // namespace vitrine::devices

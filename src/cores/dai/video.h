// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::dai {

// The DAI's programmable picture. It follows a list in RAM, read downwards from the top: two control bytes, which say
// how many lines a strip has, how it is drawn and in how many dots, then the strip's words.
//
//   first byte    7,6  graphics in four colours, characters in four, graphics in sixteen, characters in sixteen
//                 5,4  88, 176, 352 or 528 dots a line (11, 22, 44 or 66 words)
//                 3-0  lines of the strip, less one
//   second byte   7    put the colour of bits 3-0 into the palette register of bits 5,4
//                 6    0: the strip is one word, drawn all along the line
//
// Of each word the byte at the higher address holds dots or a character, the other dots or colours. A character comes
// out of its generator one place late, so it is drawn with the colours of the word after its own; the ROM's cursor
// counts on it.
//
// Times are in the machine's 22 MHz clock, counted from the start of a field. The reference manual (Data Applications
// International, 1980), its circuit diagrams and MAME's DAI driver describe it.
class Video {
public:
  static constexpr int kLineClocks = 1408; // 64 us
  static constexpr int kLines = 312;
  static constexpr int kPageLines = 10; // how long the field's pulse lasts, before the list starts
  // What a television shows: 52 us of a line and 288 lines.
  static constexpr int kVisibleWidth = 1144;
  static constexpr int kVisibleLines = 288;
  static constexpr int kVirtualWidth = 384;

  // `top` is the list's first address.
  Video(std::span<const std::uint8_t> ram, std::span<const std::uint8_t> characters, std::uint16_t top);

  void begin_field();
  // Draws all that is read from the RAM before `clock`.
  void run_to(int clock) {
    while (next_clock_ < clock) {
      step();
    }
  }
  [[nodiscard]] static bool page(int clock) { return clock < kPageLines * kLineClocks; }

  [[nodiscard]] const std::uint32_t* pixels() const { return framebuffer_.data(); }
  void sync_state(emu::StateArchive& archive);

private:
  void step();
  void begin_line();
  void end_line();
  void draw_word(std::uint8_t high, std::uint8_t low);
  [[nodiscard]] std::uint8_t fetch() { return ram_[address_-- % ram_.size()]; }

  std::span<const std::uint8_t> ram_;
  std::span<const std::uint8_t> characters_;
  std::uint16_t top_;

  int next_clock_ = 0; // when the next word is read
  int line_ = 0;
  int column_ = 0; // the next word of the line

  std::uint16_t address_ = 0; // the next byte
  std::uint16_t strip_ = 0;   // the strip's first word
  std::uint8_t mode_ = 0;
  bool one_word_ = false; // the strip repeats its only word
  int strip_line_ = 0;
  int strip_lines_ = 0;
  std::array<std::uint8_t, 4> palette_{};
  std::uint8_t character_ = 0; // the dots waiting for the next place
  std::uint8_t background_ = 0;

  std::vector<std::uint32_t> framebuffer_;
};

} // namespace vitrine::cores::dai

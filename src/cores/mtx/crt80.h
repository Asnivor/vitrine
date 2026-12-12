// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::mtx {

// The 80-column board of the FDX and the SDX's CP/M systems: 2K of character RAM and 2K of attribute RAM behind
// an address latch, shown by an HD6845S on its own monitor (15 MHz / 8 a character, 8 pixels across, 10 lines a
// row). Ports (MEMU's mon.c and MAME's sdx.cpp): &30 the address's low byte, and the write itself when the high
// byte's bit 7 is set (bit 6 the character, bit 5 the attribute, from the latches); &31 the high byte (bits 0-2
// the address); &32 the character latch (read: the character at the address, bit 7 clear); &33 the attribute
// latch (likewise); &38 and &39 the 6845's address and data. Reading &30 rings the bell.
//
// An attribute is the foreground's RGB (bits 0-2), the background's (3-5), blink (6), and the graphics set (7: the
// character's eight bits as a 2 x 4 block). The characters come from the board's PROMs: a dump when one is to hand
// (MAME's 4K alpha PROM, or primrosebank's 8K dump of both, the graphics PROM in its first half and the alpha in
// its second); else MEMU's drawing of the alpha set (public domain) and the graphics set worked out from the code,
// which the graphics PROM's dump bears out to the bit.
class Crt80 {
public:
  static constexpr int kWidth = 640; // 80 characters of 8
  static constexpr int kMaxHeight = 300;

  Crt80();

  void reset();
  bool read(int port, std::uint8_t& value);
  bool write(int port, std::uint8_t value);

  // A character PROM dump (16 bytes a character, 10 used), replacing the drawn one: 4K the alpha PROM alone, 8K
  // the graphics PROM then the alpha.
  void set_font(std::span<const std::uint8_t> prom);

  // Draws the screen as the 6845 is set (once a frame; `frame` counts frames for the blink and the cursor).
  void render(std::uint64_t frame);
  [[nodiscard]] const std::uint32_t* pixels() const { return frame_.data(); }
  [[nodiscard]] int height() const { return height_; }
  // Whether software has set the 6845 up (CP/M's start does).
  [[nodiscard]] bool programmed() const { return regs_[1] != 0 && regs_[6] != 0; }
  [[nodiscard]] std::uint8_t reg(int r) const { return regs_[static_cast<std::size_t>(r & 31)]; }
  [[nodiscard]] std::span<std::uint8_t> chars() { return chars_; }
  [[nodiscard]] std::span<std::uint8_t> attrs() { return attrs_; }

  void sync_state(emu::StateArchive& ar);

private:
  std::array<std::uint8_t, 2048> chars_{}, attrs_{};
  std::array<std::uint8_t, 18> regs_{};
  std::uint8_t addr_lo_ = 0, addr_hi_ = 0, char_latch_ = 0, attr_latch_ = 0, crtc_addr_ = 0;
  std::array<std::uint8_t, 256 * 10> font_{};
  std::array<std::uint8_t, 256 * 10> graphics_{};
  bool graphics_prom_ = false; // graphics_ holds the graphics PROM's dump
  std::vector<std::uint32_t> frame_;
  int height_ = 240;
};

} // namespace vitrine::cores::mtx

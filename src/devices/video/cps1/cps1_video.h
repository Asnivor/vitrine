// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) Paul Leaman
// Copyright (c) Jose Tejada Gomez, Andrea Bogazzi
// Derived from: MAME @ db241df3f0 src/mame/capcom/cps1_v.cpp, src/mame/capcom/cps1.h
// Derived from: jtcores @ b22b813d459f cores/cps1/hdl/{jtcps1_colmix,jtcps1_dma,jtcps1_obj_line_table,jtcps1_pal}.v,
// cores/cps1/hdl/pal_lut.hex
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// The video of Capcom's CPS-1 boards: the CPS-A, which fetches three layers of tiles and up to 256 sprites from 192K of
// RAM, and the CPS-B, which puts one over the other. Which of the CPS-B's registers is which changes from game to game,
// as a protection, and so does the PAL that says which tiles are for what.
class Cps1Video {
public:
  static constexpr int kWidth = 384;
  static constexpr int kHeight = 224;
  static constexpr int kDots = 512; // of a line, 8 million a second
  static constexpr int kLines = 262;
  static constexpr int kFirstLine = 16;                  // that is shown
  static constexpr int kLastLine = kFirstLine + kHeight; // the first that isn't: the interrupt
  static constexpr std::size_t kRamWords = 0x18000;

  // A register of the CPS-B as its offset in bytes; negative if there is none.
  using Register = std::int8_t;
  struct Registers {
    Register id;
    std::uint16_t id_value;
    std::array<Register, 2> factors; // of its multiplier
    std::array<Register, 2> product; // the lower half first
    Register layers;
    std::array<Register, 4> priorities;
    Register palette;
    std::array<std::uint8_t, 3> enables; // the bits in `layers` for scroll 1 to 3
  };

  enum Kind : std::uint8_t { kSprites = 1, kScroll1 = 2, kScroll2 = 4, kScroll3 = 8, kAll = 15 };
  // Codes are in units of 64 bytes.
  struct Range {
    std::uint8_t kinds;
    std::uint32_t first;
    std::uint32_t last;
    std::uint8_t bank;
  };
  struct Map {
    std::array<std::uint32_t, 4> banks; // their sizes
    std::span<const Range> ranges;
  };

  Cps1Video();

  // All three stay their owner's. The graphics are eight dots in four bytes, the first dot in bit 7 and the lowest
  // plane in the first byte.
  void set_board(const Registers& registers, const Map& map, std::span<const std::uint8_t> graphics);

  void power_on();

  void write_a(unsigned offset, std::uint16_t value);
  void write_b(unsigned offset, std::uint16_t value, std::uint16_t mask);
  // What the chip itself has to say at this offset, FFFFh if nothing.
  [[nodiscard]] std::uint16_t read_b(unsigned offset) const;

  // At the start of each of the kLines lines: draws it if it's shown. Gives the time that the DMA then keeps the
  // memories for itself, in 120ths of a microsecond.
  int begin_line(int line);

  [[nodiscard]] std::span<const std::uint32_t> pixels() const { return pixels_; }
  [[nodiscard]] std::span<std::uint16_t> memory() { return ram_; }
  [[nodiscard]] std::span<const std::uint16_t> memory() const { return ram_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kColors = 0xC00;
  static constexpr std::size_t kSpriteWords = 0x400;
  static constexpr std::size_t kNoTile = ~std::size_t{0};

  // A dot of a layer: its colour's number with the pen in the lowest four bits, and the tile's group above that.
  using Line = std::array<std::uint16_t, kWidth>;

  [[nodiscard]] std::uint16_t setting(Register which) const {
    return which < 0 ? std::uint16_t{0} : b_[static_cast<std::size_t>(which) / 2];
  }
  [[nodiscard]] std::uint16_t word(std::size_t address) const {
    return address < ram_.size() ? ram_[address] : std::uint16_t{0};
  }
  [[nodiscard]] std::size_t base(unsigned number, std::size_t alignment) const;
  [[nodiscard]] std::size_t tile_address(Kind kind, std::uint32_t code) const;
  [[nodiscard]] unsigned pen(std::size_t tile, unsigned row_size, unsigned x, unsigned y) const;
  [[nodiscard]] bool is_on(std::size_t scroll) const;

  void copy_palette();
  void draw_line(int line);
  void draw_scroll(std::size_t scroll, int line);
  void draw_sprites(int line);
  void mix(int line);
  [[nodiscard]] int dma_time(int line) const;

  const Registers* registers_ = nullptr;
  Map map_{};
  std::span<const std::uint8_t> graphics_;

  std::vector<std::uint16_t> ram_;
  std::array<std::uint16_t, 32> a_{};
  std::array<std::uint16_t, 32> b_{};
  std::array<std::uint16_t, kSpriteWords> sprites_{}; // of the picture that is shown
  std::array<std::uint16_t, kColors> palette_{};
  bool palette_waits_ = false; // its address was written

  std::array<std::uint32_t, kColors> shown_{}; // what palette_ looks like
  std::array<Line, 4> lines_{};                // the sprites' and the scrolls'
  std::vector<std::uint32_t> pixels_;
};

} // namespace vitrine::devices

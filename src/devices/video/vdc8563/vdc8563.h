// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

class Vdc8563 {
public:
  static constexpr int kWidth = 720, kHeight = 256;
  using Frame = std::array<std::uint32_t, kWidth * kHeight>;

  Vdc8563(bool revision_8568, bool ram64k) : mask_(ram64k ? 0xffff : 0x3fff), revision_(revision_8568 ? 2 : 1) {}

  void reset() {
    regs_.fill(0);
    selected_ = 0;
    busy_ = remaining_ = 0;
    dot_ = line_ = frames_ = 0;
  }

  void select(std::uint8_t reg) { selected_ = reg & 63; }
  [[nodiscard]] std::uint8_t status() const {
    const bool blank = line_ >= regs_[6] * ((regs_[9] & 31u) + 1u);
    return static_cast<std::uint8_t>(revision_ | (blank ? 0x20 : 0) | (busy_ ? 0 : 0x80));
  }

  [[nodiscard]] std::uint8_t peek() const {
    if (selected_ == 31) {
      return load(address(18));
    }
    return selected_ < regs_.size() ? regs_[selected_] : 0xff;
  }

  std::uint8_t read() {
    const auto value = peek();
    if (selected_ == 31 && !busy_) {
      set_address(18, address(18) + 1);
      busy_ = 8;
    }
    return value;
  }

  void write(std::uint8_t value) {
    if (selected_ >= regs_.size() || busy_) {
      return;
    }
    regs_[selected_] = value;
    if (selected_ == 30) {
      remaining_ = value ? value : 256;
      busy_ = 8;
    } else if (selected_ == 31) {
      store_next(value);
      busy_ = 8;
    }
  }

  void tick(unsigned clocks) {
    dot_ += clocks;
    const unsigned scanline = (regs_[0] + 1u) * static_cast<unsigned>(cell_width());
    if (dot_ >= scanline) {
      line_ += dot_ / scanline;
      dot_ %= scanline;
      const unsigned total = (regs_[4] + 1u) * ((regs_[9] & 31u) + 1u) + (regs_[5] & 31u);
      if (line_ >= total) {
        frames_ += line_ / total;
        line_ %= total;
      }
    }
    while (busy_ && clocks >= busy_) {
      clocks -= busy_;
      busy_ = 0;
      if (!remaining_) {
        break;
      }
      if (regs_[24] & 0x80) {
        const auto source = address(32);
        store_next(load(source));
        set_address(32, source + 1);
      } else {
        store_next(regs_[31]);
      }
      if (--remaining_) {
        busy_ = 8;
      }
    }
    busy_ -= std::min(busy_, clocks);
  }

  [[nodiscard]] std::span<std::uint8_t> ram() { return {ram_.data(), mask_ + 1u}; }

  void draw(Frame& frame) const {
    static constexpr std::array<std::uint32_t, 16> rgb{
        0xff000000, 0xff555555, 0xff0000aa, 0xff5555ff, 0xff00aa00, 0xff55ff55, 0xff00aaaa, 0xff55ffff,
        0xffaa0000, 0xffff5555, 0xffaa00aa, 0xffff55ff, 0xffaa5500, 0xffffff55, 0xffaaaaaa, 0xffffffff};
    frame.fill(rgb[regs_[26] & 15]);
    const bool bitmap = (regs_[25] & 0x80) != 0;
    const bool attributes = (regs_[25] & 0x40) != 0;
    const int scale = (regs_[25] & 0x10) ? 2 : 1;
    const int width = cell_width() * scale;
    const int height = (regs_[9] & 31) + 1;
    const int columns = regs_[1];
    const int pitch = columns + regs_[27];
    const int xstart = (kWidth - width * columns) / 2;
    const int ystart = (kHeight - height * regs_[6]) / 2;
    const int glyph_base = (regs_[28] & 0xe0) << 8;
    const int glyph_height = height > 16 ? 32 : 16;
    const int pixel_width = std::min<int>((regs_[22] & 15) + 1, 8);
    const int xscroll = std::clamp(cell_width() - 1 - (regs_[25] & 15), 0, cell_width() - 1);
    const bool blink = (frames_ & ((regs_[24] & 0x20) ? 16u : 8u)) != 0;
    const int cursor_mode = (regs_[10] >> 5) & 3;
    const bool cursor_on = cursor_mode == 0 || (cursor_mode >= 2 && (frames_ & (8u << (cursor_mode - 2))));
    for (int y = std::max(0, ystart); y < std::min(kHeight, ystart + height * regs_[6]); ++y) {
      const int scan = y - ystart + (regs_[24] & 31);
      const int glyph_line = scan % height;
      for (int col = 0; col < columns; ++col) {
        const int x = xstart + col * width - xscroll * scale;
        if (x >= kWidth || x + width <= 0) {
          continue;
        }
        const int offset = scan / height * pitch + col;
        const auto screen = static_cast<std::uint16_t>(address(12) + offset);
        const int attr = attributes ? load(static_cast<std::uint16_t>(address(20) + offset)) : regs_[26] >> 4;
        const int glyph = load(screen) + ((attributes && (attr & 0x80)) ? 256 : 0);
        auto bits = bitmap ? load(static_cast<std::uint16_t>(address(12) + scan * pitch + col))
                           : load(static_cast<std::uint16_t>(glyph_base + glyph * glyph_height + glyph_line));
        if (!bitmap && glyph_line > (regs_[23] & 31)) {
          bits = 0;
        }
        if (attributes && (attr & 0x20) && glyph_line == (regs_[29] & 31)) {
          bits = 0xff;
        }
        if (attributes && (attr & 0x10) && blink) {
          bits = 0;
        }
        if ((attributes && (attr & 0x40)) != ((regs_[24] & 0x40) != 0)) {
          bits ^= 0xff;
        }
        if (!bitmap && cursor_on && screen == address(14) && glyph_line >= (regs_[10] & 31) &&
            glyph_line <= (regs_[11] & 31)) {
          bits ^= 0xff;
        }
        for (int dx = std::max(0, -x); dx < std::min(width, kWidth - x); ++dx) {
          const int bit = dx / scale;
          if (bit < pixel_width && (bits & (0x80 >> bit))) {
            frame[static_cast<std::size_t>(y * kWidth + x + dx)] = rgb[attr & 15];
          }
        }
      }
    }
  }

  void sync_state(emu::StateArchive& ar) {
    ar.section("VDC", 1, [&] {
      ar.sync_array("RAM", ram());
      ar.sync_array("Registers", std::span(regs_));
      ar.sync("Register select", selected_);
      ar.sync("Busy clocks", busy_);
      ar.sync("Block count", remaining_);
      ar.sync("Dot", dot_);
      ar.sync("Line", line_);
      ar.sync("Frames", frames_);
    });
  }

private:
  [[nodiscard]] std::uint16_t address(int reg) const {
    return static_cast<std::uint16_t>((regs_[reg] << 8) | regs_[reg + 1]);
  }
  void set_address(int reg, std::uint16_t value) {
    regs_[reg] = static_cast<std::uint8_t>(value >> 8);
    regs_[reg + 1] = static_cast<std::uint8_t>(value);
  }
  [[nodiscard]] std::uint16_t physical(std::uint16_t addr) const {
    if (mask_ == 0xffff && !(regs_[28] & 0x10)) {
      return static_cast<std::uint16_t>((addr & 0x7f) | ((addr & 0x3f80) << 1));
    }
    return addr & mask_;
  }
  [[nodiscard]] std::uint8_t load(std::uint16_t addr) const { return ram_[physical(addr)]; }
  void store_next(std::uint8_t value) {
    const auto dest = address(18);
    ram_[physical(dest)] = value;
    set_address(18, dest + 1);
  }
  [[nodiscard]] int cell_width() const { return (regs_[22] >> 4) + 1; }

  const std::uint16_t mask_;
  const std::uint8_t revision_;
  std::array<std::uint8_t, 65536> ram_{};
  std::array<std::uint8_t, 37> regs_{};
  std::uint8_t selected_ = 0;
  unsigned busy_ = 0, remaining_ = 0, dot_ = 0, line_ = 0, frames_ = 0;
};

} // namespace vitrine::devices

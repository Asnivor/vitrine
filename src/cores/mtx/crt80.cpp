// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/mtx/crt80.h"

#include <algorithm>
#include <string>

namespace vitrine::cores::mtx {

namespace {

constexpr std::array<std::uint8_t, 256 * 10> kDrawnFont = {
#include "cores/mtx/crt80_font.inc"
};

// the attribute's three bits of red, green and blue
constexpr std::uint32_t rgb(int c) {
  return 0xFF000000u | ((c & 1) != 0 ? 0xFF0000u : 0) | ((c & 2) != 0 ? 0x00FF00u : 0) | ((c & 4) != 0 ? 0x0000FFu : 0);
}

} // namespace

Crt80::Crt80() {
  font_ = kDrawnFont;
  frame_.assign(static_cast<std::size_t>(kWidth) * kMaxHeight, 0xFF000000u);
}

void Crt80::reset() {
  regs_ = {};
  addr_lo_ = addr_hi_ = char_latch_ = attr_latch_ = crtc_addr_ = 0;
}

void Crt80::set_font(std::span<const std::uint8_t> prom) {
  constexpr std::size_t kProm = 256 * 16;
  if (prom.size() < kProm) {
    return;
  }
  const auto alpha = prom.size() >= 2 * kProm ? prom.subspan(kProm, kProm) : prom.first(kProm);
  for (std::size_t c = 0; c < 256; ++c) {
    for (std::size_t r = 0; r < 10; ++r) {
      font_[c * 10 + r] = alpha[c * 16 + r];
    }
  }
  graphics_prom_ = prom.size() >= 2 * kProm;
  if (graphics_prom_) {
    for (std::size_t c = 0; c < 256; ++c) {
      for (std::size_t r = 0; r < 10; ++r) {
        graphics_[c * 10 + r] = prom[c * 16 + r];
      }
    }
  }
}

bool Crt80::read(int port, std::uint8_t& value) {
  const auto at = static_cast<std::size_t>(((addr_hi_ & 0x07) << 8) | addr_lo_);
  switch (port) {
  case 0x30:
    value = 0xFF;
    return true; // (the bell)
  case 0x32:
    value = (addr_hi_ & 0x80) == 0 ? chars_[at] : 0xFF;
    return true;
  case 0x33:
    value = (addr_hi_ & 0x80) == 0 ? attrs_[at] : 0xFF;
    return true;
  case 0x38:
    value = crtc_addr_;
    return true;
  case 0x39:
    // (every register reads back, as MEMU lets it: the drivers read the cursor's address)
    value = crtc_addr_ < regs_.size() ? regs_[crtc_addr_] : 0;
    return true;
  default:
    return false;
  }
}

bool Crt80::write(int port, std::uint8_t value) {
  switch (port) {
  case 0x30: {
    addr_lo_ = value;
    if ((addr_hi_ & 0x80) != 0) {
      const auto at = static_cast<std::size_t>(((addr_hi_ & 0x07) << 8) | addr_lo_);
      if ((addr_hi_ & 0x40) != 0) {
        chars_[at] = char_latch_;
      }
      if ((addr_hi_ & 0x20) != 0) {
        attrs_[at] = attr_latch_;
      }
    }
    return true;
  }
  case 0x31:
    addr_hi_ = value;
    return true;
  case 0x32:
    char_latch_ = value;
    return true;
  case 0x33:
    attr_latch_ = value;
    return true;
  case 0x38:
    crtc_addr_ = static_cast<std::uint8_t>(value & 0x1F);
    return true;
  case 0x39:
    if (crtc_addr_ < regs_.size()) {
      regs_[crtc_addr_] = value;
    }
    return true;
  default:
    return false;
  }
}

void Crt80::render(std::uint64_t frame) {
  const int cols = std::min<int>(regs_[1], 80);
  const int rows = regs_[6] & 0x7F;
  const int raster = (regs_[9] & 0x1F) + 1;
  height_ = std::clamp(rows * raster, 1, kMaxHeight);
  if (!programmed()) {
    height_ = 240;
    std::fill(frame_.begin(), frame_.end(), 0xFF000000u);
    return;
  }
  const int start = ((regs_[12] & 0x07) << 8) | regs_[13];
  const int cursor = ((regs_[14] & 0x07) << 8) | regs_[15];
  const int cursor_from = regs_[10] & 0x1F, cursor_to = regs_[11] & 0x1F;
  bool cursor_shown = true;
  switch ((regs_[10] >> 5) & 3) {
  case 1:
    cursor_shown = false;
    break;
  case 2:
    cursor_shown = (frame / 8) % 2 == 0;
    break; // 1/16 of the field rate
  case 3:
    cursor_shown = (frame / 16) % 2 == 0;
    break; // 1/32
  default:
    break;
  }
  const bool blink_off = (frame / 16) % 2 != 0;
  std::fill(frame_.begin(), frame_.end(), 0xFF000000u);
  for (int y = 0; y < height_; ++y) {
    const int row = y / raster, line = y % raster;
    auto* out = frame_.data() + static_cast<std::size_t>(y) * kWidth;
    for (int c = 0; c < cols; ++c) {
      const int at = (start + row * cols + c) & 0x7FF;
      const int code = chars_[static_cast<std::size_t>(at)];
      const int attr = attrs_[static_cast<std::size_t>(at)];
      std::uint8_t bits = 0;
      if ((attr & 0x80) != 0 && graphics_prom_) {
        bits = line < 10 ? graphics_[static_cast<std::size_t>(code) * 10 + static_cast<std::size_t>(line)] : 0;
      } else if ((attr & 0x80) != 0) {
        // the graphics set: the code's bits as 2 x 4 blocks (bits 0-1 the top pair ... 6-7 the bottom)
        const int pair = line < 3 ? 0 : line < 5 ? 1 : line < 7 ? 2 : 3;
        bits = static_cast<std::uint8_t>(((code >> (pair * 2)) & 1 ? 0xF0 : 0) |
                                         ((code >> (pair * 2 + 1)) & 1 ? 0x0F : 0));
        if (line >= 10) {
          bits = 0;
        }
      } else if (line < 10) {
        bits = font_[static_cast<std::size_t>(code) * 10 + static_cast<std::size_t>(line)];
      }
      if ((attr & 0x40) != 0 && blink_off) {
        bits = 0;
      }
      if (at == cursor && cursor_shown && line >= cursor_from && line <= cursor_to) {
        bits = static_cast<std::uint8_t>(~bits);
      }
      const auto fg = rgb(attr & 7), bg = rgb((attr >> 3) & 7);
      for (int b = 0; b < 8; ++b) {
        out[c * 8 + b] = ((bits << b) & 0x80) != 0 ? fg : bg;
      }
    }
  }
}

void Crt80::sync_state(emu::StateArchive& ar) {
  ar.section("crt80", 1, [&] {
    ar.sync_array("chars", std::span(chars_));
    ar.sync_array("attrs", std::span(attrs_));
    ar.sync_array("regs", std::span(regs_));
    ar.sync("addr_lo", addr_lo_);
    ar.sync("addr_hi", addr_hi_);
    ar.sync("char_latch", char_latch_);
    ar.sync("attr_latch", attr_latch_);
    ar.sync("crtc_addr", crtc_addr_);
  });
}

} // namespace vitrine::cores::mtx

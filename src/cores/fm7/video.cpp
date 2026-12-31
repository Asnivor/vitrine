// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Barry Rodewald
// Derived from: MAME @ db241df3f0 src/mame/fujitsu/fm7_v.cpp (page addressing, palette, ALU and line registers)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/fm7/video.h"
#include "devices/video/dots/dots.h"

#include <algorithm>
#include <array>
#include <cstdlib>

namespace vitrine::cores::fm7 {
namespace {
constexpr int kFine = 4, kAccessPage = 0x20, kDisplayPage = 0x40;
constexpr int kExecute = 0x80, kConditional = 0x40, kUnequal = 0x20;
enum Register {
  kCommand,
  kColour,
  kMask,
  kCompare,
  kDisable = 11,
  kTile,
  kOffset = 16,
  kStyle = 18,
  kStartX = 20,
  kStartY = 22,
  kEndX = 24,
  kEndY = 26
};
enum Operation { kSet, kClear, kOr, kAnd, kXor, kNot, kPaint, kTest };
constexpr std::uint32_t kRgb[] = {0xff000000, 0xff0000ff, 0xffff0000, 0xffff00ff,
                                  0xff00ff00, 0xff00ffff, 0xffffff00, 0xffffffff};

devices::CrtMonitor::Profile profile() {
  devices::CrtMonitor::Profile tube;
  tube.line_pixels = tube.buffer_width = Video::kDots;
  tube.h_pulse_centre = 44;
  tube.pixel_hz = 16'128'000;
  tube.field_lines = Video::kLines;
  tube.buffer_lines = 2 * Video::kLines;
  tube.trim_left = tube.trim_right = (Video::kDots - 720) / 2;
  tube.trim_top = Video::kLines - 240 - 6;
  tube.trim_bottom = Video::kLines - 240 + 6;
  return tube;
}
} // namespace

Video::Video() : monitor_(profile()) { reset(); }

void Video::reset() {
  enabled_ = analogue_ = false;
  mask_ = flags_ = selected_ = matches_ = busy_ = 0;
  offsets_.fill(0);
  alu_.fill(0);
  palette_.fill(kRgb[0]);
  pens_ = {0, 1, 2, 3, 4, 5, 6, 7};
}

void Video::scroll(bool low, int value) {
  auto& offset = offsets_[(flags_ & kAccessPage) != 0];
  if (low) {
    offset = (offset & 0x3F00) | (value & ((flags_ & kFine) != 0 ? 255 : 224));
  } else {
    offset = ((value & 63) << 8) | (offset & 255);
  }
}

int Video::translate(int address) const {
  const int page = (flags_ & kAccessPage) != 0 ? 1 : 0;
  const int wrap = analogue_ ? kPlane / 2 - 1 : kPlane - 1;
  return page * kPage + (address & ~wrap) + ((address + offsets_[page]) & wrap);
}

std::uint8_t Video::read(int address, bool effects) {
  if ((mask_ & (1 << (address / kPlane))) != 0) {
    return 255;
  }
  // MAME vram_r triggers a read-modify-write even on a CPU read.
  if (effects && (alu_[kCommand] & kExecute) != 0) {
    operate(address);
  }
  return ram_[translate(address)];
}

void Video::write(int address, std::uint8_t value) {
  if ((mask_ & (1 << (address / kPlane))) != 0) {
    return;
  }
  if ((alu_[kCommand] & kExecute) != 0) {
    operate(address);
  } else {
    ram_[translate(address)] = value;
  }
}

void Video::operate(int address) {
  const int base = translate(address % kPlane);
  const int command = alu_[kCommand];
  const int op = command & 7;
  int preserve = alu_[kMask];
  if (op == kTest || (command & kConditional) != 0) {
    matches_ = 0;
    for (int index = kCompare; index < kDisable; ++index) {
      const int colour = alu_[index];
      if ((colour & 0x80) != 0) { // disabled comparison
        continue;
      }
      int equal = 255;
      for (int plane = 0; plane < 3; ++plane) {
        if ((alu_[kDisable] & (1 << plane)) == 0) {
          equal &= ram_[base + plane * kPlane] ^ ((colour & (1 << plane)) != 0 ? 0 : 255);
        }
      }
      matches_ |= equal;
    }
    if (op == kTest) {
      return;
    }
    preserve |= (command & kUnequal) != 0 ? matches_ : ~matches_;
  }
  for (int plane = 0; plane < 3; ++plane) {
    if ((alu_[kDisable] & (1 << plane)) != 0) {
      continue;
    }
    auto& target = ram_[base + plane * kPlane];
    int result = (alu_[kColour] & (1 << plane)) != 0 ? 255 : 0;
    switch (op) {
    case kClear:
      result = 0;
      break;
    case kOr:
      result |= target;
      break;
    case kAnd:
      result &= target;
      break;
    case kXor:
      result ^= target;
      break;
    case kNot:
      result = ~target;
      break;
    case kPaint:
      result = alu_[kTile + plane];
      break;
    }
    target = static_cast<std::uint8_t>((target & preserve) | (result & ~preserve));
  }
}

std::uint8_t Video::alu_read(int reg) const {
  if (reg == kCompare) {
    return static_cast<std::uint8_t>(matches_);
  }
  return reg == kDisable ? alu_[reg] | 0xF8 : reg < kCompare ? alu_[reg] : 255;
}

void Video::alu_write(int reg, std::uint8_t value) {
  alu_[reg] = value;
  if (reg == kEndY + 1 && (alu_[kCommand] & kExecute) != 0) {
    draw_line();
  }
}

void Video::draw_line() {
  const auto word = [&](int index) { return 256 * alu_[index] + alu_[index + 1]; };
  int x = word(kStartX) & 1023, y = word(kStartY) & 511;
  const int end_x = word(kEndX) & 1023, end_y = word(kEndY) & 511;
  const int dx = std::abs(end_x - x), dy = std::abs(end_y - y);
  const int origin = word(kOffset) * 2;
  int error = dx - dy;
  // MAME av_line_draw estimates one microsecond per sixteen pixels.
  busy_ = 1 + std::max(dx, dy) / 8;
  for (int pixel = 0;; ++pixel) {
    if ((word(kStyle) & (0x8000 >> (pixel % 16))) != 0) {
      alu_[kMask] = static_cast<std::uint8_t>(~(128 >> (x % 8)));
      operate((origin + y * (analogue_ ? 40 : 80) + x / 8) % kPlane);
    }
    if (x == end_x && y == end_y) {
      break;
    }
    const int twice = 2 * error;
    if (twice > -dy) {
      error -= dy;
      x += x < end_x ? 1 : -1;
    }
    if (twice < dx) {
      error += dx;
      y += y < end_y ? 1 : -1;
    }
  }
}

void Video::palette(int port, int value) {
  if (port == 0) {
    selected_ = (selected_ & 255) | ((value & 15) << 8);
  } else if (port == 1) {
    selected_ = (selected_ & 0xF00) | value;
  } else {
    constexpr int kShift[] = {0, 16, 8}; // blue, red, green
    const int shift = kShift[port - 2];
    auto& pen = palette_[selected_];
    pen = (pen & ~(255u << shift)) | (static_cast<unsigned>((value & 15) * 17) << shift);
  }
}

void Video::mix(int y) {
  // In MAME screen_update_fm7 each 16 KiB blue, red or green plane
  // splits into two 8 KiB planes in 320 mode. Page 0 holds bits 3,2.
  const int columns = analogue_ ? 40 : 80;
  const int page = (flags_ & kDisplayPage) != 0 ? 1 : 0;
  for (int column = 0; column < columns; ++column) {
    const int address = y * columns + column;
    int bytes[12]{};
    for (int plane = 0; plane < 3; ++plane) {
      if ((mask_ & (16 << plane)) != 0) {
        continue;
      }
      if (analogue_) {
        for (int bit = 0; bit < 4; ++bit) {
          const int bank = 3 - bit;
          const int offset = (address + offsets_[bank / 2]) % (kPlane / 2);
          bytes[plane * 4 + bit] = ram_[bank / 2 * kPage + plane * kPlane + bank % 2 * (kPlane / 2) + offset];
        }
      } else {
        bytes[plane] = ram_[page * kPage + plane * kPlane + (address + offsets_[page]) % kPlane];
      }
    }
    std::array<devices::Dots, 2> pens{}; // the first eight layers and the last four
    for (int layer = 0; layer < (analogue_ ? 12 : 3); ++layer) {
      pens[layer / 8] |= devices::dots_of(static_cast<std::uint8_t>(bytes[layer])) << (layer % 8);
    }
    for (int dot = 0; dot < 8; ++dot) {
      const int x = column * 8 + dot;
      const std::size_t pen = devices::dot_at(pens[0], dot) | devices::dot_at(pens[1], dot) << 8;
      if (analogue_) {
        pixels_[2 * x] = pixels_[2 * x + 1] = palette_[pen];
      } else {
        pixels_[x] = kRgb[pens_[pen]];
      }
    }
  }
}

void Video::raster(int line, bool render) {
  const int y = line - kTop;
  const bool visible = enabled_ && y >= 0 && y < kHeight;
  if (visible && render) {
    mix(y);
  }
  std::array<std::uint32_t, kDots> dots;
  dots.fill(kRgb[0]);
  if (visible) {
    std::copy_n(pixels_.data(), 640, dots.data() + (kDots - 640) / 2);
  }
  monitor_.video_line(dots.data(), kDots, kDots - 76, kDots - 12, line < 3, render);
  if (line == kLines - 1) {
    monitor_.end_frame();
  }
}

emu::VideoView Video::view() const {
  return {monitor_.picture().data(),
          monitor_.width(),
          monitor_.height(),
          monitor_.width(),
          monitor_.width(),
          monitor_.virtual_height(),
          2};
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    monitor_.sync_state(archive);
    archive.sync_array("ram", std::span(ram_));
    archive.sync_array("pens", std::span(pens_));
    archive.sync_array("palette", std::span(palette_));
    archive.sync_array("offsets", std::span(offsets_));
    archive.sync_array("alu", std::span(alu_));
    archive.sync("enabled", enabled_);
    archive.sync("analogue", analogue_);
    archive.sync("flags", flags_);
    archive.sync("mask", mask_);
    archive.sync("selected", selected_);
    archive.sync("matches", matches_);
    archive.sync("busy", busy_);
  });
}
} // namespace vitrine::cores::fm7

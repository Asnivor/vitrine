// SPDX-License-Identifier: LGPL-2.1-or-later
// copyright-holders:Angelo Salese, Barry Rodewald
// Derived from: MAME @ db241df3f0 src/mame/sharp/x1.cpp and x1_v.cpp (PCG addressing and display mixer)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/x1/video.h"

#include "devices/video/dots/dots.h"

#include <algorithm>
#include <array>
#include <stdexcept>

namespace vitrine::cores::x1 {
namespace {

constexpr int kDots = 1024;
constexpr int kText = 0x800;
constexpr int kKanji = 0x1000;
constexpr int kPlane = 0x4000;
constexpr int kBank = 3 * kPlane;
constexpr int kCells = 0x800;
constexpr int kPcg = 0x20;
constexpr int kReverse = 8;
constexpr int kBlink = 16;
constexpr int kDoubleHeight = 0x40;
constexpr int kDoubleWidth = 0x80;
enum Register { kColumns = 1, kRows = 6, kVsync, kMaxRaster = 9, kStartHigh = 12, kStartLow };
enum Port {
  kKanjiLow = 0xE80,
  kKanjiHigh,
  kKanjiSelect,
  kBlue = 0x1000,
  kRed = 0x1100,
  kGreen = 0x1200,
  kPriority = 0x1300,
  kFont = 0x1400,
  kPattern = 0x1500,
  kIndex = 0x1800,
  kData,
  kScreen = 0x1FD0,
  kClip = 0x1FE0,
  kAttribute = 0x2000,
  kCharacter = 0x3000,
  kExtension = 0x3800
};

constexpr std::uint32_t kPalette[] = {0xff000000, 0xff0000ff, 0xffff0000, 0xffff00ff,
                                      0xff00ff00, 0xff00ffff, 0xffffff00, 0xffffffff};

devices::CrtMonitor::Profile profile(int lines) {
  devices::CrtMonitor::Profile tube;
  tube.line_pixels = tube.buffer_width = kDots;
  tube.h_pulse_centre = 44;
  tube.pixel_hz = kDots * lines * 60;
  tube.field_lines = lines;
  tube.buffer_lines = 2 * lines;
  tube.trim_left = tube.trim_right = (kDots - 720) / 2;
  // The tube starts at the end of VSYNC and draws two rows per raster.
  const int visible = lines == Video::kLines ? 240 : 408;
  tube.trim_top = lines - visible - 6;
  tube.trim_bottom = lines - visible + 6;
  return tube;
}

} // namespace

Video::Video(const emu::CoreCreateParams& params, bool turbo) : turbo_(turbo), monitor_(profile(kLines)) {
  const auto load = [&](const std::string& part, std::size_t size) {
    auto data = params.firmware ? params.firmware("x1." + part) : std::nullopt;
    if (!data || data->size() != size) {
      throw std::runtime_error("The Sharp X1 needs its " + part + " ROM.");
    }
    return std::move(*data);
  };
  const auto font = load(turbo ? "turbo_font" : "font", font_.size());
  std::copy(font.begin(), font.end(), font_.begin());
  if (turbo) {
    turbo_monitor_.emplace(profile(kTurboLines));
    black_.assign(static_cast<std::size_t>(turbo_monitor_->width()) * turbo_monitor_->height(), 0xFF000000u);
    const auto ank = load("ank", ank_.size());
    std::copy(ank.begin(), ank.end(), ank_.begin());
    // init_x1_kanji interleaves the left and right 16-byte halves from separate chips.
    constexpr int kOrder[] = {4, 2, 3, 1};
    for (int chip = 0; chip < 4; ++chip) {
      const auto data = load("kanji" + std::to_string(kOrder[chip]), 32768);
      for (int i = 0; i < 32768; ++i) {
        kanji_[(chip / 2) * 65536 + (i / 16) * 32 + (chip % 2) * 16 + i % 16] = data[i];
      }
    }
  }
}

void Video::reset(bool power) {
  if (power) {
    text_.fill(0);
    gram_.fill(0);
    pcg_.fill(0);
    crtc_.hard_reset();
  }
  low_resolution_ = true;
  screen_ = priority_ = clip_ = 0;
  palette_ = {0xAA, 0xCC, 0xF0};
}

int Video::start() const { return (crtc_.reg(kStartHigh) << 8) | crtc_.reg(kStartLow); }

int Video::status() const {
  // x1_portb_r holds VSYNC high from the programmed sync row to the field boundary.
  const int height = crtc_.reg(kMaxRaster) + 1;
  return (line_ < height * crtc_.reg(kRows) ? 0x80 : 0) | (line_ >= height * crtc_.reg(kVsync) ? 4 : 0);
}

// The cell addressed by the beam, for PCG/ANK reads and compatibility-mode writes.
int Video::pcg_beam_address(int dot) const {
  const int height = std::min(8, crtc_.reg(kMaxRaster) + 1);
  const int column = dot * (crtc_.reg(0) + 1) / kDots;
  const int cell = (start() + line_ / height * crtc_.reg(kColumns) + column) & 0x7FF;
  return text_[kText + cell] * 8 + line_ % height;
}

// High-speed mode addresses a sentinel cell instead of the beam; the first of these with the PCG attribute.
int Video::pcg_address(int port, int dot) const {
  if ((screen_ & 0x20) != 0) {
    for (int cell : {0x7FF, 0x3FF, 0x5FF, 0x1FF}) {
      if ((text_[cell] & kPcg) != 0) {
        return text_[kText + cell] * 8 + ((port >> 1) & 7);
      }
    }
    return text_[kText + 0x3FF] * 8 + ((port >> 1) & 7);
  }
  return pcg_beam_address(dot);
}

// High-speed Kanji reads use the first of those cells WITHOUT the PCG attribute (MAME check_chr_addr).
int Video::chr_address() const {
  for (int cell : {0x7FF, 0x3FF, 0x5FF, 0x1FF}) {
    if ((text_[cell] & kPcg) == 0) {
      return cell;
    }
  }
  return 0x3FF;
}

int Video::text_address(int port) const {
  const int base = port < kCharacter ? 0 : turbo_ && port >= kExtension ? kKanji : kText;
  return base + (port & 0x7FF);
}

int Video::gram_bank() const { return (screen_ & 0x10) != 0 ? kBank : 0; }

int Video::kanji_offset() const {
  // JIS groups supported by MAME jis_convert, in glyph pairs.
  struct Group {
    int first, last, base;
  };
  constexpr Group kGroups[] = {{0xE00, 0xE9F, 0xE0}, {0xF00, 0x109F, 0x4C0}, {0x1100, 0x129F, 0x2C0},
                               {0x100, 0x1FF, 0x40}, {0x500, 0x6FF, 0x240},  {0x300, 0x4FF, 0x440}};
  for (const auto& group : kGroups) {
    if (address_ >= group.first && address_ <= group.last) {
      return (group.base + ((address_ & 0xFFF0) - group.first) / 8) * 16 + (address_ & 15);
    }
  }
  return address_ & 15;
}

std::uint8_t Video::read(int port, int dot) {
  if (port >= kPlane) {
    return gram_[gram_bank() + port - kPlane];
  }
  if (port >= kAttribute) {
    return text_[text_address(port)];
  }
  if (port >= kFont && port < kIndex) {
    if (turbo_ && port < kPattern && (screen_ & 0x20) != 0) {
      // High-speed mode: port 1400h-14FFh reads Kanji ROM, not the ANK font.
      // Derived from: MAME @ db241df3f0 src/mame/sharp/x1.cpp x1_state::pcg_r.
      const int cell = chr_address();
      const int extension = text_[kKanji + cell];
      const int glyph = (text_[kText + cell] | (extension << 8)) & 0xFFF;
      const int index = glyph * 32 + (port & 0x0F) + ((extension & 0x40) >> 2);
      return kanji_[static_cast<std::size_t>(index)];
    }
    const auto index = pcg_beam_address(dot);
    return port < kPattern ? font_[index] : pcg_[index + ((port - kPattern) >> 8) * kCells];
  }
  if (turbo_ && (port == kKanjiLow || port == kKanjiHigh)) {
    if (port == kKanjiHigh) {
      latch_ = (latch_ + 1) & 0xFFFF;
    }
    return kanji_[kanji_offset() + (port - kKanjiLow) * 16];
  }
  return turbo_ && port == kClip ? static_cast<std::uint8_t>(clip_) : 0xFF;
}

void Video::write(int port, std::uint8_t value, int dot, bool extended) {
  if (extended) {
    // The addressed plane is inhibited. The low quarter enables all three.
    for (int plane = 0; plane < 3; ++plane) {
      if (port / kPlane != plane + 1) {
        gram_[gram_bank() + plane * kPlane + (port & 0x3FFF)] = value;
      }
    }
  } else if (port >= kPlane) {
    gram_[gram_bank() + port - kPlane] = value;
  } else if (port >= kAttribute) {
    text_[text_address(port)] = value;
  } else if (port >= kBlue && port < kPriority) {
    palette_[(port - kBlue) >> 8] = value;
  } else if ((port & 0xFF00) == kPriority) {
    priority_ = value;
  } else if (port >= kPattern && port < kIndex) {
    pcg_[pcg_address(port, dot) + ((port - kPattern) >> 8) * kCells] = value;
  } else if (port == kIndex) {
    crtc_.write_index(value);
  } else if (port == kData) {
    crtc_.write_data(value);
  } else if (turbo_ && (port & 0xFFF0) == kScreen) {
    screen_ = value;
  } else if (turbo_ && port == kClip) {
    clip_ = value;
  } else if (turbo_ && port == kKanjiLow) {
    latch_ = (latch_ & 0xFF00) | value;
  } else if (turbo_ && port == kKanjiHigh) {
    latch_ = (latch_ & 0xFF) | (value << 8);
  } else if (turbo_ && port == kKanjiSelect) {
    if (select_ == 0 && (value & 1) != 0) {
      address_ = latch_;
    }
    select_ = value & 1;
  }
}

void Video::raster(std::uint64_t frame) {
  const int columns = crtc_.reg(kColumns);
  const int height = crtc_.reg(kMaxRaster) + 1;
  const int row = line_ / height;
  const int scan = (line_ % height) >> ((screen_ & 3) == 3 ? 1 : 0);
  const int scale = low_resolution_ ? 2 : 1;
  // SCRN D6 selects 16 raster graphics. Rows 8..15 use the other set of planes.
  const bool second_bank = ((screen_ & 8) != 0) != ((screen_ & 0x40) != 0 && (scan & 8) != 0);
  const int bank = second_bank ? kBank : 0;
  pixels_.fill(kPalette[0]);
  if (row >= crtc_.reg(kRows)) {
    return;
  }
  bool second = false;
  for (int column = 0; column < std::min(columns, 80 / scale); ++column) {
    const int cell = (start() + row * columns + column) & 0x7FF;
    const int source = (cell - (second ? 1 : 0)) & 0x7FF;
    const auto attribute = text_[source];
    const auto character = text_[kText + source];
    const auto extension = text_[kKanji + source];
    const bool wide = (attribute & kDoubleWidth) != 0;
    int glyph_row = scan;
    if ((attribute & kDoubleHeight) != 0) {
      const auto above = (source - columns) & 0x7FF;
      const bool bottom = row > 0 && text_[above] == attribute && text_[kText + above] == character;
      glyph_row = (scan + (bottom ? height : 0)) / 2;
    }
    int bits = 0;
    if ((extension & 0x80) != 0) {
      const int glyph = character + (extension & 15) * 256;
      bits = kanji_[glyph * 32 + ((extension & 0x40) >> 2) + (glyph_row & 15)];
      if ((extension & 0x20) != 0 && scan == height - 1) {
        bits = 0xFF;
      }
    } else if ((screen_ & 4) != 0) {
      bits = ank_[0x1000 + character * 16 + (glyph_row & 15)];
    } else if (glyph_row < 8) {
      bits = font_[character * 8 + glyph_row];
    }
    const int graphic = bank + cell + (scan & 7) * kCells;
    // The eight dots of a pattern; a wide character's half has four, each twice.
    const auto dots_of = [wide, second](int pattern) {
      if (wide) {
        const int half = (second ? pattern : pattern >> 4) & 15;
        const int spread = (half & 8) << 3 | (half & 4) << 2 | (half & 2) << 1 | (half & 1);
        pattern = spread | spread << 1;
      }
      return devices::dots_of(static_cast<std::uint8_t>(pattern));
    };
    const devices::Dots shape = dots_of(bits);
    devices::Dots inks = 0, pens = 0;
    for (int plane = 0; plane < 3; ++plane) {
      if ((attribute & (1 << plane)) != 0) {
        inks |= ((attribute & kPcg) != 0 ? dots_of(pcg_[plane * kCells + character * 8 + (glyph_row & 7)]) : shape) << plane;
      }
      pens |= devices::dots_of(gram_[graphic + plane * kPlane]) << plane;
    }
    const int blinks = (attribute & kBlink) != 0 && (frame & 16) != 0 ? 7 : 0;
    for (int x = 0; x < 8; ++x) {
      int ink = static_cast<int>(devices::dot_at(inks, x)) ^ blinks;
      const int pen = static_cast<int>(devices::dot_at(pens, x));
      // Priority is per bitmap index, before the three palette lookups.
      if ((priority_ & (1 << pen)) != 0 || (ink == 0 && (attribute & kReverse) == 0)) {
        ink = ((palette_[0] >> pen) & 1) | (((palette_[1] >> pen) & 1) << 1) | (((palette_[2] >> pen) & 1) << 2);
        if ((pen == 0 && (clip_ & 16) != 0) || (pen == 1 && (clip_ & 32) != 0)) {
          ink = 0;
        }
      } else if ((attribute & kReverse) != 0) {
        ink ^= 7;
      }
      if ((clip_ & 8) != 0 && (attribute & 31) == (clip_ & 7) && (priority_ & (1 << pen)) == 0 &&
          devices::dot_at(shape, x) != 0) {
        ink = 0;
      }
      const int offset = (column * 8 + x) * scale;
      pixels_[offset] = kPalette[ink];
      if (scale == 2) {
        pixels_[offset + 1] = kPalette[ink];
      }
    }
    second = wide && !second;
  }
}

int Video::begin_frame() {
  // SCRN D0 changes the line frequency. Latch it at a field boundary
  // so a mode change cannot shorten the current CPU frame.
  high_scan_ = turbo_ && (screen_ & 1) != 0;
  return high_scan_ ? kTurboLines : kLines;
}

void Video::draw_line(int line, bool render, std::uint64_t frame) {
  const int lines = high_scan_ ? kTurboLines : kLines;
  const int active = high_scan_ ? 400 : 200;
  line_ = (line + lines - (lines - active) / 2) % lines;
  auto& monitor = high_scan_ ? *turbo_monitor_ : monitor_;
  if (render && line_ < active) {
    raster(frame);
  }
  std::array<std::uint32_t, kDots> dots;
  dots.fill(kPalette[0]);
  if (render && line_ < active) {
    std::copy_n(pixels_.data(), 640, dots.data() + (kDots - 640) / 2);
  }
  monitor.video_line(dots.data(), kDots, kDots - 76, kDots - 12, line < 3, render);
  constexpr int kHorizontalTotal = 0;
  for (int i = 0; i <= crtc_.reg(kHorizontalTotal); ++i) {
    crtc_.clock();
  }
}

void Video::end_frame() {
  // a field at 60 Hz either way: 262 lines (15.72 kHz) or the turbo's 416 (24.96 kHz)
  const int lines = high_scan_ ? kTurboLines : kLines;
  timebase_.frame(std::int64_t{lines} * 6'000, 6'000, 1'000'000'000 / 60);
  (high_scan_ ? *turbo_monitor_ : monitor_).end_frame();
}

void Video::set_dual_scan(bool dual) {
  timebase_.set_scan(dual ? devices::MonitorScan::x1_dual() : devices::MonitorScan::standard());
}

emu::VideoView Video::view() const {
  const auto& monitor = high_scan_ ? *turbo_monitor_ : monitor_;
  if (!timebase_.showing() && !black_.empty()) {
    return {black_.data(),
            monitor.width(),
            monitor.height(),
            monitor.width(),
            monitor.width(),
            monitor.virtual_height(),
            2};
  }
  return {monitor.picture().data(),
          monitor.width(),
          monitor.height(),
          monitor.width(),
          monitor.width(),
          monitor.virtual_height(),
          2};
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 2, [&] {
    crtc_.sync_state(archive);
    monitor_.sync_state(archive);
    if (turbo_monitor_) {
      archive.sync("high_scan", high_scan_);
      archive.section("turbo_monitor", 1, [&] { turbo_monitor_->sync_state(archive); });
      if (archive.section_version() >= 2) {
        timebase_.sync_state(archive);
      }
    }
    archive.sync_array("text", std::span(text_));
    archive.sync_array("gram", std::span(gram_));
    archive.sync_array("pcg", std::span(pcg_));
    archive.sync_array("palette", std::span(palette_));
    archive.sync("low_resolution", low_resolution_);
    archive.sync("line", line_);
    archive.sync("screen", screen_);
    archive.sync("priority", priority_);
    archive.sync("clip", clip_);
    archive.sync("latch", latch_);
    archive.sync("address", address_);
    archive.sync("select", select_);
  });
}

} // namespace vitrine::cores::x1

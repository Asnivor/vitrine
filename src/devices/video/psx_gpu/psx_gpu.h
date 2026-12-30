// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Sony PlayStation GPU, from psx-spx Graphics Processing Unit. GP0 packets
// enter a 16-word FIFO. The board supplies elapsed GPU clocks and scan position.
// VRAM is always addressed as 1024 by 512 little-endian halfwords, including
// when the display controller reads three successive bytes per pixel.
class PsxGpu {
public:
  void sync_state(emu::StateArchive& archive);
  explicit PsxGpu(bool early = false);
  void gp1(std::uint32_t value);
  bool gp0(std::uint32_t value);
  void advance(unsigned clocks);
  std::uint32_t read();
  std::uint32_t status() const;
  bool irq() const { return irq_; }
  // The video clocks until the next command in the FIFO is taken, or 0 if none waits.
  unsigned next_command() const { return queued_ != 0 ? busy_ : 0; }
  unsigned busy() const { return busy_; } // the video clocks until it has drawn
  bool fifo_space() const { return queued_ < fifo_.size() && !downloading_; }
  bool write_blocked() const { return queued_ == fifo_.size() && busy_ != 0; }
  unsigned dot_divisor() const;
  unsigned mode() const { return mode_; }
  unsigned display_start() const { return start_; }
  unsigned horizontal() const { return horizontal_; }
  unsigned vertical() const { return vertical_; }
  void scan(unsigned line, unsigned field);
  std::uint32_t pixel(unsigned column, unsigned row) const;
  // `pixels.size()` of them side by side from the picture's left edge, `skip` further in.
  void read_line(unsigned skip, unsigned row, std::span<std::uint32_t> pixels) const;
  std::span<std::uint16_t> vram() { return vram_; }

private:
  struct Vertex {
    int x = 0, y = 0;
    std::array<int, 5> attributes{}; // R, G, B, U, V
  };
  struct CacheLine {
    unsigned tag = 0xffffffff;
    std::array<std::uint16_t, 4> data{};
  };
  enum Group : unsigned { kMisc, kPolygon, kLine, kRectangle, kCopy, kUpload, kDownload, kEnvironment };
  enum Attribute : unsigned { kPage = 1, kWindow, kTopLeft, kBottomRight, kOffset, kMask };
  static unsigned address(unsigned x, unsigned y) { return ((y & 511) << 10) | (x & 1023); }
  void flush();
  bool writable_line(unsigned y) const {
    // In 480-line interlace, DFE clear protects the field being displayed.
    return (mode_ & 0x24) != 0x24 || (settings_[kPage] & 0x400) != 0 || (y & 1) != field_;
  }
  void pump();
  void accept(std::uint32_t value);
  unsigned length() const;
  void execute();
  void fill();
  void transfer();
  unsigned next_pixel();
  void store(unsigned destination, unsigned colour);
  void invalidate();
  void load_palette();
  Vertex vertex(unsigned position, unsigned colour, unsigned uv) const;
  void polygon();
  void triangle(Vertex first, Vertex second, Vertex third);
  void line();
  void rectangle();
  bool visible(int x, int y) const;
  // How a shape's pixels are made, the same for all of them.
  struct Style {
    bool textured = false, raw = false, transparent = false, dither = false;
    unsigned blend = 0;
  };
  Style style() const;
  bool reads_back(const Style& style) const { return style.transparent || (settings_[kMask] & 2) != 0; }
  // Where a texture is, from the registers.
  struct Sampler {
    unsigned keep_x = 0, keep_y = 0, put_x = 0, put_y = 0; // the texture window
    unsigned depth = 0, left = 0, top = 0;
  };
  Sampler sampler() const;
  std::uint16_t texture(const Sampler& from, int u, int v);
  using Attributes = std::array<std::int64_t, 5>; // red, green, blue, U and V, with twelve bits of fraction
  using Span = void (PsxGpu::*)(const Style& style, const Sampler& from, int y, int begin, int end, Attributes values,
                                const Attributes& steps);
  template <bool kTextured, bool kRaw, bool kTransparent, bool kDithered>
  void draw_span(const Style& style, const Sampler& from, int y, int begin, int end, Attributes values,
                 const Attributes& steps);
  static Span span_for(const Style& style);

  std::array<std::uint16_t, 1024 * 512> vram_{};
  std::array<CacheLine, 256> texture_cache_{};
  std::array<std::uint16_t, 256> colours_{};
  unsigned cached_palette_ = 0, colour_count_ = 0;
  std::array<std::uint32_t, 16> fifo_{};
  std::array<std::uint32_t, 12> packet_{};
  std::array<std::uint32_t, 7> settings_{};
  unsigned head_ = 0, queued_ = 0, used_ = 0, busy_ = 0;
  unsigned command_ = 0, palette_ = 0;
  bool continuation_ = false;
  unsigned origin_ = 0, width_ = 0, cursor_ = 0, remaining_ = 0;
  bool downloading_ = false;
  unsigned latch_ = 0, dma_ = 0, mode_ = 0, start_ = 0;
  unsigned horizontal_ = 0, vertical_ = 0, field_ = 0, odd_ = 0;
  bool early_ = false, disabled_ = true, irq_ = false;
  bool high_page_ = false;
};

} // namespace vitrine::devices

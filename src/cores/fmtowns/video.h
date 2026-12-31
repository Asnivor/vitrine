// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright 2020 Soji Yamakawa (CaptainYS, http://www.ysflight.com)
// Derived from: Tsugaru @ 778cfd6898
//               src/towns/crtc/crtc.cpp and render/render.cpp (the registers' meanings and the video memory's
// layouts)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/fmtowns/sprites.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::fmtowns {

// The FM Towns' picture: the CRTC with its one or two layers, the palettes, and the FM-R's planes on top of the first
// layer. A raster is drawn when it ends; a write that changes the picture part way along first draws what the beam has
// already passed.
//
// The picture is laid out by time: each layer's place is its registers' clocks after horizontal sync, and what is handed
// out is a window on the line, as wide as a monitor adjusted for the machine's standard modes shows it. So the modes with
// other pixel clocks (many games use 256 dots at 21 MHz) come out as wide as they are on the machine.
class Video {
public:
  static constexpr std::size_t kMemoryBytes = 0x80000;
  static constexpr std::uint32_t kLayerBytes = 0x40000;
  // 640 standard dots, two each, and 480 rasters, with a border.
  static constexpr int kWidth = 1344;
  static constexpr int kHeight = 544;
  static constexpr int kVirtualHeight = 1088;

  explicit Video(int sprite_ns);
  void reset();

  [[nodiscard]] std::int64_t next_event() const;
  void run_to(std::int64_t time);

  // ---- ports ----
  void write_crtc_address(std::uint8_t value) { crtc_address_ = value & 31; }                // 440h
  void write_crtc(std::uint16_t value, std::uint16_t mask, std::int64_t time);               // 442h
  [[nodiscard]] std::uint16_t read_crtc(std::int64_t time) const;
  void write_output_address(std::uint8_t value) { output_address_ = value & 3; }             // 448h
  void write_output(std::uint8_t value, std::int64_t time);                                  // 44Ah
  [[nodiscard]] std::uint8_t read_output() const { return output_[output_address_]; }
  std::uint8_t read_status();                                                                // 44Ch
  void write_palette_code(std::uint8_t value) { palette_code_ = value; }                     // FD90h
  void write_palette(int gun, std::uint8_t value, std::int64_t time);                        // FD92h, 94h, 96h
  [[nodiscard]] std::uint8_t read_palette_code() const { return palette_code_; }
  [[nodiscard]] std::uint8_t read_palette(int gun) const;
  void write_digital_palette(int index, std::uint8_t value);                                 // FD98h to FD9Fh
  [[nodiscard]] std::uint8_t read_digital_palette(int index) const {
    return digital_palette_[static_cast<std::size_t>(index)];
  }
  void write_layers_shown(std::uint8_t value, std::int64_t time);                            // FDA0h
  [[nodiscard]] bool vertical_sync() const;
  [[nodiscard]] bool horizontal_sync(std::int64_t time) const;
  void write_mask_address(std::uint8_t value) { mask_address_ = value & 1; }                 // 458h
  [[nodiscard]] std::uint8_t read_mask_address() const { return mask_address_; }
  void write_mask(int byte, std::uint8_t value) {                                            // 45Ah
    write_mask_[static_cast<std::size_t>(mask_address_ * 2 + byte)] = value;
  }
  [[nodiscard]] std::uint8_t read_mask(int byte) const {
    return write_mask_[static_cast<std::size_t>(mask_address_ * 2 + byte)];
  }
  // The FM-R's: which planes are written and which is read (FF81h), what shows (FF82h), and the page used (FF83h).
  void write_plane_mask(std::uint8_t value) { plane_mask_ = value; }
  [[nodiscard]] std::uint8_t read_plane_mask() const { return plane_mask_; }
  void write_plane_display(std::uint8_t value, std::int64_t time);
  void write_plane_page(std::uint8_t value) { plane_page_ = (value & 0x10) != 0 ? 0x20000 : 0; }

  // A vertical sync has begun since this was last taken.
  bool take_vertical_sync() {
    const bool began = sync_began_;
    sync_began_ = false;
    return began;
  }

  // ---- memory ----
  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }
  [[nodiscard]] std::span<std::uint8_t> sprite_memory() { return sprite_memory_; }
  [[nodiscard]] Sprites& sprites() { return sprites_; }
  [[nodiscard]] const Sprites& sprites() const { return sprites_; }
  // Where a byte of the one-layer window is: its double words lie alternately in the two layers.
  [[nodiscard]] static std::uint32_t interleaved(std::uint32_t offset) {
    return (offset & 4) << 16 | (offset & 0x7FFF8) >> 1 | (offset & 3);
  }
  void write_masked(std::uint32_t address, std::uint8_t value) {
    const std::uint8_t mask = write_mask_[address & 3];
    std::uint8_t& cell = memory_[address & (kMemoryBytes - 1)];
    cell = static_cast<std::uint8_t>((cell & ~mask) | (value & mask));
  }
  // The FM-R's four planes, a bit of each dot at a time: C0000h to C7FFFh.
  [[nodiscard]] std::uint8_t read_plane(std::uint32_t offset) const;
  void write_plane(std::uint32_t offset, std::uint8_t value);

  // ---- the picture ----
  [[nodiscard]] const std::uint32_t* pixels() const { return picture_.data(); }
  [[nodiscard]] std::uint32_t fields() const { return fields_; }
  // Hundredths of a hertz.
  [[nodiscard]] std::int64_t line_rate() const;
  // Twice the rasters of a field: an odd number is interlaced.
  [[nodiscard]] int half_lines() const;
  [[nodiscard]] bool one_layer() const { return (output_[0] & 0x10) == 0; }
  [[nodiscard]] std::uint16_t crtc_register(int index) const { return crtc_[static_cast<std::size_t>(index)]; }
  [[nodiscard]] std::uint8_t output_register(int index) const { return output_[static_cast<std::size_t>(index)]; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kMaxDots = 1024;

  // How a layer lies on the current line.
  struct Layer {
    int left = 0;  // clocks after the line's start
    int right = 0;
    int zoom = 1;
    int skip = 0;  // dots of the line's memory passed over at its left
    int bits = 4;
    bool operator==(const Layer&) const = default;
  };

  [[nodiscard]] std::int64_t oscillator() const;
  [[nodiscard]] int line_clocks() const;
  [[nodiscard]] int clock_at(std::int64_t time) const;
  [[nodiscard]] Layer layer_place(int index) const;
  [[nodiscard]] bool layer_shown(int index) const;
  [[nodiscard]] bool layer_on_line(int index) const;
  [[nodiscard]] std::uint32_t colour16(int layer, int code) const { return palette16_[static_cast<std::size_t>(layer)][static_cast<std::size_t>(code)]; }
  void start_line();
  void begin_field();
  void advance_layers();
  void draw_to(int column);
  void draw_partial(std::int64_t time);
  void draw_layer(int index, const Layer& place, bool front);
  void map_window();
  [[nodiscard]] int row() const;

  std::vector<std::uint8_t> memory_;
  std::vector<std::uint8_t> sprite_memory_;
  Sprites sprites_;

  std::array<std::uint16_t, 32> crtc_{};
  std::array<std::uint8_t, 4> output_{};
  std::uint8_t crtc_address_ = 0;
  std::uint8_t output_address_ = 0;
  std::array<std::array<std::uint32_t, 16>, 2> palette16_{};
  std::array<std::uint32_t, 256> palette256_{};
  std::uint8_t palette_code_ = 0;
  std::array<std::uint8_t, 8> digital_palette_{};
  bool digital_changed_ = false;
  std::array<bool, 2> layers_shown_{true, true};
  std::array<std::uint8_t, 4> write_mask_{};
  std::uint8_t mask_address_ = 0;
  std::uint8_t plane_mask_ = 0x0F;
  std::uint8_t planes_shown_ = 0x0F;
  std::uint32_t plane_page_ = 0;
  std::uint32_t plane_display_ = 0;

  std::int64_t line_time_ = 0;
  std::int64_t line_end_ = 0;
  std::int64_t line_fraction_ = 0; // of a tick, in 1/oscillator
  int half_ = 0;                   // half-lines into the field at this line's start
  bool in_sync_ = false;
  bool sync_began_ = false;
  std::uint32_t fields_ = 0;
  // Each layer's first line's place in memory, taken as it begins, and the rasters and lines passed since.
  std::array<std::uint32_t, 2> start_{};
  std::array<std::uint32_t, 2> line_offset_{};
  std::array<int, 2> zoom_line_{};
  std::array<bool, 2> started_{};
  int drawn_ = 0; // columns of the window drawn on this line

  std::vector<std::uint32_t> picture_;

  // Worked out from the registers, not kept in a state.
  std::int64_t window_oscillator_ = 0;
  int window_clocks_ = 0;
  std::array<std::int16_t, kWidth> window_{}; // the clock at each column
  std::array<Layer, 2> mapped_{};
  std::array<std::array<std::int16_t, kWidth>, 2> dot_at_{}; // the layer's dot at each column, or kMaxDots for none
  std::array<std::array<std::uint32_t, kMaxDots + 1>, 2> dots_{}; // the last for no dot
};

} // namespace vitrine::cores::fmtowns

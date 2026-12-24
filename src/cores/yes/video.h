// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/crtc6845/crtc6845.h"
#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::yes {

// The :YES's picture: an HD6845S reads four bytes of the last 64K of RAM for every sixteen dots. They are two
// characters with their attributes, one of double width, or dots in four or sixteen colours. A palette of sixteen
// entries holds the colours as the PC's four lines.
class Video {
public:
  static constexpr std::size_t kMemory = 0x10000;

  explicit Video(std::vector<std::uint8_t> characters);
  Video(const Video&) = delete;
  Video& operator=(const Video&) = delete;

  void power_on();
  void reset();

  // The next sixteen dots; `memory` is those 64K.
  void clock(std::span<const std::uint8_t, kMemory> memory);
  [[nodiscard]] bool vsync() const { return crtc_.vsync(); }

  void select_register(std::uint8_t value) { crtc_.write_index(value); }
  void write_register(std::uint8_t value) { crtc_.write_data(value); }
  // Port 5E0h.
  void set_mode(std::uint8_t value) { mode_ = value; }
  // Ports 5C0h to 5DEh.
  void set_palette(std::size_t entry, std::uint8_t value);
  // The colour of a monochrome monitor's phosphor, or 0 for a colour one.
  void set_phosphor(std::uint32_t colour);

  [[nodiscard]] emu::VideoView view() const;
  [[nodiscard]] std::vector<std::uint8_t>& characters() { return characters_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kDots = 16; // a character of the CRTC's
  static constexpr int kMostColumns = 64;
  static constexpr int kPitch = kDots * kMostColumns;
  static constexpr int kMostLines = 420;

  struct Listener {
    Video* video = nullptr;
    void crtc_hsync_on() { video->end_line(); }
    void crtc_hsync_off() {}
    void crtc_vsync_on() { video->end_field(); }
    void crtc_vsync_off() {}
    void crtc_hsync_final_character() {}
    int crtc_split_address(int /*c4*/, int /*c9*/) { return -1; }
    [[nodiscard]] bool crtc_has_split() const { return false; }
  };

  void end_line();
  void end_field();
  void show();
  void draw_text(std::uint8_t* out, std::span<const std::uint8_t, 4> cell) const;
  void draw_dots(std::uint8_t* out, std::span<const std::uint8_t, 4> cell) const;

  std::vector<std::uint8_t> characters_;
  Listener listener_;
  devices::Crtc6845<Listener> crtc_;
  std::vector<std::uint8_t> drawing_; // the monitor's four lines for each dot, as the next
  std::vector<std::uint8_t> shown_;
  std::vector<std::uint32_t> pixels_;
  std::array<std::uint32_t, 16> colours_{};
  std::array<std::uint8_t, 16> palette_{};
  std::uint8_t mode_ = 0;
  int column_ = 0;
  int widest_ = 0; // columns drawn in this field
  int line_ = 0;
  int width_ = 640;
  int height_ = 250;
};

} // namespace vitrine::cores::yes

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::kc87 {

// The picture, from the counters on the schematic's sheet 3: 40 characters of 8 dots in a line of 480 dots, three dots
// to a CPU cycle, and 312 lines. Above the text there are 80 lines from the frame sync, so on a television it sits low,
// and against the left edge.
constexpr int kDotsPerCycle = 3;
constexpr int kLineDots = 480;
constexpr int kLineCycles = kLineDots / kDotsPerCycle;
constexpr int kLines = 312;
constexpr int kFrameCycles = kLines * kLineCycles;
// What a television shows of it.
constexpr int kLeftBorder = 16;
constexpr int kTopBorder = 40;
constexpr int kVisibleWidth = 376;
constexpr int kVisibleHeight = 264;

// The two pixel graphics boards.
enum class Graphics {
  None,
  Robotron, // the maker's: 256x192 in two colours beside the text's memory, at ports B8 to BA
  Krt,      // the hobbyists' KRT: 320x192, its eight pages of memory shown in place of the screen's
};

// The screen, colour and character memories, the boards that add to them and the beam.
class Video {
public:
  struct Setup {
    bool colour = false;
    bool soft_characters = false; // the character generator with RAM for the codes 80 to FF
    Graphics graphics = Graphics::None;
  };

  // `font` holds one set of 256 characters, or two (switched at port BB).
  Video(std::vector<std::uint8_t> font, const Setup& setup);

  void power_on();
  void reset();

  // ---- the CPU's side: E800 to EFFF ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const;
  void poke(std::uint16_t address, std::uint8_t value);
  // A write by the program, which the character generator's three switches see too.
  void write(std::uint16_t address, std::uint8_t value);
  // How long the CPU waits for that memory at this point of the frame: the text's part of each line is the beam's.
  [[nodiscard]] int wait(int frame_cycle) const;

  // PIO 1's port A: the number of rows and the border's colour.
  void write_port_a(std::uint8_t value) { port_a_ = value; }
  [[nodiscard]] bool takes_port(std::uint8_t port) const;
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) const;
  void write_port(std::uint16_t port, std::uint8_t value);

  // ---- the beam ----
  void begin_frame();
  void draw_until(int frame_cycle);
  [[nodiscard]] const std::uint32_t* pixels() const { return pixels_.data(); }

  [[nodiscard]] std::span<std::uint8_t> screen() { return screen_; }
  [[nodiscard]] std::span<std::uint8_t> colours() { return colours_; }
  [[nodiscard]] std::span<std::uint8_t> font() { return font_; }
  [[nodiscard]] std::span<std::uint8_t> dots() { return dots_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kBank = 1024;
  static constexpr std::size_t kFontSize = 2048;

  [[nodiscard]] int lines_per_row() const { return (port_a_ & 0x04) != 0 ? 10 : 8; }
  [[nodiscard]] int rows() const { return (port_a_ & 0x04) != 0 ? 20 : 24; }
  [[nodiscard]] bool dots_on() const { return setup_.graphics != Graphics::None && (dots_mode_ & 0x08) != 0; }
  // The cell's eight dots and their two colours (ink in bits 4 to 6, paper in 0 to 2).
  struct Cell {
    std::uint8_t pattern = 0;
    std::uint8_t colour = 0;
  };
  [[nodiscard]] Cell text_cell(int line, int column) const;
  [[nodiscard]] int border() const { return setup_.colour ? (port_a_ >> 3) & 7 : 0; }
  void draw_line_part(int line, int from, int to);

  std::vector<std::uint8_t> font_;
  Setup setup_;
  std::array<std::uint8_t, kBank> screen_{};
  std::array<std::uint8_t, kBank> colours_{};
  std::array<std::uint8_t, kBank> soft_font_{};
  std::vector<std::uint8_t> dots_; // the graphics board's memory

  std::uint8_t port_a_ = 0;
  std::uint8_t dots_mode_ = 0;    // port B8
  std::uint8_t dots_address_ = 0; // port B9
  bool second_font_ = false;
  bool soft_font_shown_ = false;
  bool soft_font_mapped_ = false; // in place of the colour memory
  std::uint8_t frame_ = 0;        // the colour card's counter of frame syncs, for blinking

  int drawn_ = 0; // dots of the frame drawn, from the first visible one of its first line
  std::array<std::uint32_t, static_cast<std::size_t>(kVisibleWidth) * kVisibleHeight> pixels_{};
};

} // namespace vitrine::cores::kc87

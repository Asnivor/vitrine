// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::rm380z {

// The 380Z's picture: 24 rows of 40 or 80 characters of 8x10 dots, 50 times a second, and behind them the 16K of the
// high resolution graphics board (HRG), 320x192 in 4 colours or 160x96 in 16, of 256. Time is the CPU's 4 MHz clock from
// the start of the frame.
//
// VDU-40, of the machines with COS 3.4: 40 columns, the SN74S262's characters, and 2x3 blocks in white and grey.
// VDU-80, of COS 4.0: 40 columns or 80, attributes, 128 characters that a program may draw, and a scroll register.
//
// The CPU and the picture can't have the memory at once: while a program has it the screen is dark.
//
// Written from the firmware reference manual (Research Machines, 1983), the COS 4.0 ROM (for the smooth scroll) and MAME's
// driver (src/mame/rm/rm380z_v.cpp, BSD-3-Clause, Wilbert Pol, Gabriele D'Antona and Robin Sergeant).
class Video {
public:
  enum class Board { kVdu40, kVdu80 };
  enum class Monitor { kColour, kWhite, kGreen };

  static constexpr int kLineCycles = 256;
  static constexpr int kLines = 312;
  static constexpr int kFrameCycles = kLineCycles * kLines;
  static constexpr std::size_t kCharacterRomSize = 0x800;    // VDU-80's: 128 characters of 16 bytes
  static constexpr std::size_t kSmallCharacterSize = 0x500; // the SN74S262's: 128 of 10

  explicit Video(Board board);

  void set_characters(std::span<const std::uint8_t, kCharacterRomSize> rom);
  void set_small_characters(std::span<const std::uint8_t, kSmallCharacterSize> rom);

  void power_on();
  void reset();

  // Port &FBFC (its bits for the VDU), &FBFD and &FBFE.
  void set_control(int now, std::uint8_t value);
  void write_counter(int now, std::uint8_t value);
  void write_row(int now, std::uint8_t value);
  [[nodiscard]] std::uint8_t read_counter() const; // a character's dots

  // The memory at &F000.
  [[nodiscard]] std::uint8_t read(std::uint16_t address) const;
  void write(int now, std::uint16_t address, std::uint8_t value);

  // The HRG board's ports, &FB00 and &FB01.
  void write_graphics_control(int now, std::uint8_t value);
  void write_graphics_page(std::uint8_t value) { graphics_page_ = value; }

  [[nodiscard]] static bool frame_blanking(int now) { return now / kLineCycles >= kHeight; }
  [[nodiscard]] static bool line_blanking(int now) { return now % kLineCycles >= kShownCycles; }

  [[nodiscard]] std::span<std::uint8_t> text() { return characters_; }
  [[nodiscard]] std::span<std::uint8_t> graphics() { return graphics_; }

  void run_until(int now);
  void end_frame();
  void set_render(bool on) { render_ = on; }
  void set_monitor(Monitor monitor);

  [[nodiscard]] emu::VideoView view() const;
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kWidth = 640;
  static constexpr int kHeight = 240;
  static constexpr int kRows = 24;
  static constexpr int kColumns = 80;
  static constexpr int kRowLines = 10;
  static constexpr int kCellDots = 8;
  static constexpr int kCellCycles = 2;
  static constexpr int kCellsPerLine = kLineCycles / kCellCycles;
  static constexpr int kShownCycles = kColumns * kCellCycles;
  static constexpr std::size_t kGraphicsSize = 0x4000;
  static constexpr std::size_t kGraphicsColours = 16;

  struct Cell {
    std::uint8_t dots = 0;
    std::uint32_t colour = 0;
  };
  enum class GraphicsMode : std::uint8_t { kOff, kHigh, kMedium0, kMedium1 };

  [[nodiscard]] bool eighty() const;
  [[nodiscard]] std::size_t text_place(std::uint16_t address) const; // kNowhere for one that isn't on the screen
  [[nodiscard]] std::size_t graphics_place(std::uint16_t address) const;
  [[nodiscard]] Cell cell_at(int line, int column) const;
  [[nodiscard]] std::uint32_t grey(int level) const;
  [[nodiscard]] std::uint32_t graphics_pixel(std::uint8_t value) const;
  void set_graphics_colour(std::size_t entry, std::uint8_t value);
  void draw_cell(int line, int column);
  void draw_graphics(int line, int column, std::uint32_t* out) const;

  static constexpr std::size_t kNowhere = SIZE_MAX;

  const Board board_;
  std::array<std::uint8_t, kCharacterRomSize> rom_{};
  std::array<std::uint8_t, kSmallCharacterSize> small_rom_{};

  std::array<std::uint8_t, kRows * kColumns> characters_{};
  std::array<std::uint8_t, kRows * kColumns> attributes_{};
  std::array<std::uint8_t, kCharacterRomSize> drawn_characters_{}; // by the program: 128 to 255
  std::array<std::uint8_t, kGraphicsSize> graphics_{};
  std::array<std::uint8_t, kGraphicsColours> palette_{};
  std::array<std::uint32_t, kGraphicsColours> palette_pixels_{};

  std::uint8_t control_ = 0;
  std::uint8_t counter_ = 0;   // port &FBFD: the scroll, and whether the text is hidden
  std::uint8_t row_ = 0;       // port &FBFE: the text's rows for the CPU
  std::uint8_t dot_line_ = 0;  // a line of a character
  std::uint8_t character_ = 0; // that a program reads or draws
  std::uint8_t graphics_control_ = 0;
  std::uint8_t graphics_page_ = 0;
  GraphicsMode graphics_mode_ = GraphicsMode::kOff;

  Monitor monitor_ = Monitor::kColour;
  bool render_ = true;
  int cell_ = 0; // of the frame, the next to draw
  std::vector<std::uint32_t> picture_;
};

} // namespace vitrine::cores::rm380z

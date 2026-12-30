// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023 Paul Scott Robson and the other authors of the Neo6502 firmware (MIT)
//
// Derived from: neo6502-firmware @ a0bc7c9592 core/firmware/common/sources/interface/editor.cpp

#pragma once

#include "cores/neo6502/display.h"
#include "cores/neo6502/memory.h"

#include <array>
#include <cstdint>

namespace vitrine::neo6502 {

// The full-screen editor, which asks the 65C02's program for lines and keys by going back to it with a number.
class Editor {
public:
  Editor(Memory& memory, Display& display) : memory_(memory), display_(display) {}
  void sync_state(emu::StateArchive& s);

  std::uint8_t start();
  std::uint8_t resume();

private:
  // What the program is to do.
  enum Wanted : std::uint8_t {
    kFinish,
    kBegin,
    kGetLine,
    kGetKey,
    kPutLine,
    kInsertALine,
    kDeleteALine,
    kNothing = 0xFF,
  };
  enum class State : std::uint8_t { kInitialise, kRepaint, kPaint, kLoadLine, kEdit, kDispatch };

  static constexpr int kTop = 1;
  static constexpr int kLines = Display::kRows - 2; // less one: the last line's number
  static constexpr int kColumns = Display::kColumns;

  [[nodiscard]] std::uint8_t initialise();
  [[nodiscard]] std::uint8_t repaint();
  [[nodiscard]] std::uint8_t paint();
  [[nodiscard]] std::uint8_t load_line();
  [[nodiscard]] std::uint8_t edit();
  [[nodiscard]] std::uint8_t dispatch();
  [[nodiscard]] bool edit_key(int key);
  void ask_for(int line);
  void paint_edited_line();
  void paint_status();
  void invert_cursor(bool shown);
  void scroll();

  Memory& memory_;
  Display& display_;
  State state_ = State::kInitialise;
  std::int16_t lines_ = 0;
  std::int16_t x_ = 0;
  std::int16_t y_ = 0;
  std::int16_t top_line_ = 0;
  std::int16_t pending_ = 0;
  std::int16_t repaint_ = 0;
  std::int16_t repaint_last_ = 0;
  std::uint8_t indent_ = 0;
  std::array<std::uint8_t, 256> line_{};
  std::uint8_t length_ = 0;
  std::uint16_t buffer_ = 0;
  std::uint16_t message_ = 0;
  bool cursor_shown_ = false;
  bool changed_ = false;
};

} // namespace vitrine::neo6502

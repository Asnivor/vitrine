// SPDX-License-Identifier: MIT AND BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// copyright-holders:Nathan Woods, Frank Palazzolo
// Derived from: BizHawk @ b30494f03b
//               src/BizHawk.Emulation.Cores/Consoles/Intellivision/STIC.cs (what may be reached when, the
//               registers' bits, the interactions)
// Derived from: MAME @ db241df3f0 src/mame/mattel/stic.cpp, stic.h, intv_m.cpp (the screen's layout, the delays, the
// bus requests) Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// General Instrument's AY-3-8900-1, the Standard Television Interface Chip (STIC): 20 by 12 cards of 8 by 8 dots, and
// eight objects that move over them. See README.md.
//
// Its clock here is the processor's cycle, and a frame begins as the picture ends. The machine asks for the
// interrupt, tells the chip when each of its times has come (the constants below), and hands it the cards.
class Ay38900 {
public:
  static constexpr int kLineCycles = 57;
  static constexpr int kLines = 262;
  static constexpr int kFrameCycles = kLineCycles * kLines;
  // After the interrupt: until here the processor can reach the registers, and until there the shapes' memories.
  static constexpr int kRegistersOpen = 2990;
  static constexpr int kShapesOpen = 3790;
  // The processor stops while the chip starts, and for each row of cards that it fetches.
  static constexpr int kStartRequest = 42;
  static constexpr int kFirstRow = 3933;
  static constexpr int kRowCycles = 16 * kLineCycles;
  static constexpr int kDelayCycles = 2 * kLineCycles;
  static constexpr int kRowRequest = 110;

  static constexpr std::size_t kColumns = 20;
  static constexpr std::size_t kRows = 12;
  static constexpr std::size_t kObjects = 8;
  static constexpr std::size_t kGromSize = 2048;
  static constexpr std::size_t kGramSize = 512;

  static constexpr int kWidth = 189;
  static constexpr int kHeight = 240;

  explicit Ay38900(std::span<const std::uint8_t, kGromSize> grom) : grom_(grom) {}

  void power_on();
  void reset();

  // ---- the frame ----
  // The picture has ended: the interrupt, and everything can be reached.
  void begin_blanking();
  // kRegistersOpen has come.
  void close_registers();
  // kShapesOpen has come. Whether there will be a picture, which needs a write to register 20h in every frame.
  bool begin_display();
  [[nodiscard]] int row_delay() const { return registers_[kRowDelay] & 7; }
  void fetch_row(std::size_t row, std::span<const std::uint16_t, kColumns> cards);
  // The last line: draws what the frame was, and sets the interactions.
  void end_display();

  [[nodiscard]] bool interrupt() const { return interrupt_; }
  void acknowledge() { interrupt_ = false; }

  // ---- the processor's side ----
  static constexpr std::uint16_t kNothing = 0xFFFF; // on the bus, while the chip is busy
  std::uint16_t read(std::size_t index);
  [[nodiscard]] std::uint16_t peek(std::size_t index) const;
  void write(std::size_t index, std::uint16_t value);
  void poke(std::size_t index, std::uint16_t value) { registers_[index] = kept(index, value); }
  // The graphics ROM and RAM hang on the chip's own bus.
  [[nodiscard]] std::uint16_t read_grom(std::uint16_t address) const {
    return shapes_open_ ? grom_[address % kGromSize] : kNothing;
  }
  [[nodiscard]] std::uint16_t read_gram(std::uint16_t address) const {
    return shapes_open_ ? gram_[address % kGramSize] : kNothing;
  }
  void write_gram(std::uint16_t address, std::uint16_t value) {
    if (shapes_open_) {
      gram_[address % kGramSize] = static_cast<std::uint8_t>(value & 0xFF);
    }
  }
  [[nodiscard]] std::span<std::uint8_t> gram() { return gram_; }

  static constexpr std::size_t kRegisters = 64;
  [[nodiscard]] const std::uint32_t* pixels() const { return pixels_.data(); }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kRowDelay = 0x31;
  static constexpr int kCard = 8;

  // What is on a dot, for the interactions: a bit for each object, and these two.
  static constexpr std::uint16_t kGround = 0x100;
  static constexpr std::uint16_t kEdge = 0x200;
  // In dots across and half dots down, as the objects are placed: the cards begin at 8 and 16.
  static constexpr int kFieldWidth = 168;
  static constexpr int kFieldHeight = 210;
  static constexpr int kFieldLeft = kCard;
  static constexpr int kFieldTop = 2 * kCard;

  static std::uint16_t kept(std::size_t index, std::uint16_t value);
  [[nodiscard]] std::uint8_t shape(bool gram, std::size_t card, std::size_t row) const {
    const std::size_t at = card * kCard + row;
    return gram ? gram_[at % kGramSize] : grom_[at % kGromSize];
  }
  void draw_cards();
  void draw_card(std::size_t column, std::size_t row, std::uint16_t card);
  void draw_squares(std::size_t column, std::size_t row, std::uint16_t card);
  void put_ground(int x, int y, std::uint8_t colour, bool solid);
  void draw_object(std::size_t index);
  void draw_edges();
  void interact();
  void show();

  std::span<const std::uint8_t, kGromSize> grom_;
  std::array<std::uint8_t, kGramSize> gram_{};
  std::array<std::uint16_t, kRegisters> registers_{};
  std::array<std::uint16_t, kColumns * kRows> cards_{};
  bool interrupt_ = false;
  bool registers_open_ = true;
  bool shapes_open_ = true;
  bool wanted_ = false;     // register 20h was written
  bool displays_ = false;   // in this frame
  bool two_colour_ = false; // foreground/background mode, instead of the colour stack

  // While a picture is made (not state)
  std::size_t stack_ = 0;
  std::array<std::uint8_t, static_cast<std::size_t>(kFieldWidth) * kFieldHeight> colours_{};
  std::array<std::uint16_t, static_cast<std::size_t>(kFieldWidth) * kFieldHeight> contents_{};
  std::array<std::uint32_t, static_cast<std::size_t>(kWidth) * kHeight> pixels_{};
};

} // namespace vitrine::devices

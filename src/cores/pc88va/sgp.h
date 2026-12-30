// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Angelo Salese
// Derived from: MAME @ db241df3f0 src/mame/nec/pc88va_sgp.cpp (the command list and the transfers)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <span>

namespace vitrine::cores::pc88va {

// The Super Graphic Processor: it reads a list of commands out of main memory and copies blocks of dots between main,
// text and graphics memory, with raster operations and transparency. Its registers are ports 500 to 507. Time is master
// ticks.
//
// A list is carried out at once when it is started, and the processor then counts as busy for as long as the transfers
// would have taken. NEC's timings aren't known: the memory's cycle is a guess (kWordTicks).
class Sgp {
public:
  // What the processor's own address space shows.
  struct Memory {
    std::span<std::uint8_t> ram;             // 000000
    std::span<const std::uint8_t> font;      // 100000
    std::span<std::uint8_t> user_characters; // 150000
    std::span<std::uint8_t> text;            // 180000
    std::span<std::uint8_t> graphics;        // 200000
  };

  explicit Sgp(const Memory& memory) : memory_(memory) {}

  void reset();
  // Registers 0 to 7.
  [[nodiscard]] std::uint8_t read(int reg) const;
  void write(int reg, std::uint8_t value, std::int64_t time);

  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return busy_until_; }
  [[nodiscard]] bool interrupt() const { return interrupt_; }

  void sync_state(emu::StateArchive& archive);

private:
  // A block of dots.
  struct Block {
    int first_dot = 0;
    int depth = 0; // the logarithm of its bits a dot, but 3 is 16
    int width = 0;
    int height = 0;
    int pitch = 0;
    std::uint32_t address = 0;
  };

  [[nodiscard]] const std::uint8_t* at(std::uint32_t address) const;
  [[nodiscard]] std::uint8_t* writable_at(std::uint32_t address);
  [[nodiscard]] std::uint8_t read_byte(std::uint32_t address) const;
  [[nodiscard]] std::uint16_t read_word(std::uint32_t address) const;
  void write_byte(std::uint32_t address, std::uint8_t value);

  [[nodiscard]] int read_dot(const Block& block, std::uint32_t row, int dot) const;
  void write_dot(const Block& block, std::uint32_t row, int dot, int value);
  void draw_dot(int mode, const Block& block, std::uint32_t row, int dot, int source, bool shown);

  void start();
  [[nodiscard]] Block read_block(std::uint32_t address) const;
  void copy(int mode, bool repeat);
  void line(int mode, const Block& target);
  void clear(std::uint32_t address, std::uint32_t words);
  void scan(bool left);
  void charge(std::int64_t words);

  Memory memory_;
  std::uint32_t list_ = 0;
  std::uint8_t control_ = 0;
  std::uint32_t work_ = 0; // 58 bytes that it asks for; what it keeps there isn't known
  std::uint16_t colour_ = 0;
  Block source_;
  Block target_;
  std::int64_t duration_ = 0; // of the list being carried out
  std::int64_t busy_until_ = INT64_MAX;
  bool interrupt_ = false;
};

} // namespace vitrine::cores::pc88va

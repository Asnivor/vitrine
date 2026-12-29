// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (c) Aaron Giles
// Derived from: MAME @ db241df3f0 src/mame/atari/jagobj.ipp (how objects are drawn and stepped)
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/jaguar/memory.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::jaguar {

// Tom's object processor: on every line of the picture it goes through a list of objects in the memory and draws what
// each has on that line into a line buffer. The list is changed as it goes: the next line's data, the height left.
//
// A line's work is done here at once. Its cost comes back, and the board takes it from the bus. See docs/jaguar.md.
class ObjectProcessor {
public:
  static constexpr int kLineWords = 720; // 360 pixels of 32 bits
  using Line = std::array<std::uint16_t, kLineWords>;

  // What it asks of the others.
  struct Outcome {
    int ticks = 0;
    bool calls_gpu = false;
    bool calls_host = false;
  };

  explicit ObjectProcessor(Memory& memory) : memory_(memory) {}

  void power_on() {
    colours_.fill(0);
    lines_ = {};
    reset();
  }
  void reset() {
    list_ = pointer_ = 0;
    object_ = 0;
    front_ = 0;
    flag_ = waiting_ = false;
  }

  // The list's address comes with its halves the other way round: the low one is at F00020h.
  void write_list_low(std::uint16_t value) { list_ = (list_ & 0xFFFF0000) | (value & 0xFFF8U); }
  void write_list_high(std::uint16_t value) { list_ = (list_ & 0xFFFF) | static_cast<std::uint32_t>(value) << 16; }

  // The next line: the buffer just filled is shown, the other cleared with `background` if there is one.
  void swap_buffers() { front_ ^= 1; }
  void clear(std::uint16_t background) { back().fill(background); }

  // The list from its beginning, for the half line `line`. `limit` is the time there is until the next one.
  Outcome begin(std::uint32_t line, bool second_half, bool interlaced, int limit);

  // The GPU has written the flag, which is also its leave to go on after its object.
  Outcome write_flag(bool value);
  [[nodiscard]] bool waiting() const { return waiting_; }

  // The object that called the GPU or the host, 16 bits at a time from the lowest.
  [[nodiscard]] std::uint16_t object_word(unsigned index) const {
    return static_cast<std::uint16_t>(object_ >> 16 * index & 0xFFFF);
  }

  [[nodiscard]] Line& front() { return lines_[front_]; }
  [[nodiscard]] Line& back() { return lines_[front_ ^ 1U]; }
  [[nodiscard]] Line& line(unsigned index) { return lines_[index & 1]; }
  // There are two equal tables, for two pixels at a time; every write goes to both.
  [[nodiscard]] std::span<std::uint16_t> colours() { return colours_; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Bitmap;

  Outcome run();
  std::uint32_t bitmap(std::uint32_t address, std::uint64_t first, bool scaled, int& ticks);
  void draw(const Bitmap& object, int& ticks);
  void draw_scaled(const Bitmap& object, unsigned scale, int& ticks);
  void plot(const Bitmap& object, int x, std::uint32_t pixel);
  [[nodiscard]] bool branches(std::uint64_t object) const;
  [[nodiscard]] static int phrase_ticks(std::uint32_t address, int ram_ticks);

  Memory& memory_;
  std::array<Line, 2> lines_{};
  std::array<std::uint16_t, 256> colours_{};
  std::uint64_t object_ = 0;
  std::uint32_t list_ = 0;
  std::uint32_t pointer_ = 0; // where it goes on after the GPU's object
  std::uint32_t line_ = 0;
  std::int32_t left_ = 0;
  std::uint8_t front_ = 0;
  bool second_half_ = false;
  bool interlaced_ = false;
  bool flag_ = false;
  bool waiting_ = false;
};

} // namespace vitrine::cores::jaguar

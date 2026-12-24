// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/upd7220/upd7220.h"
#include "emu/core.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::a5105 {

// The picture: a U82720 (NEC's uPD7220) with 64K words of its own, and the VIS, Robotron's own chip, which makes dots and
// colours of the words. Time is the CPU's clock.
class Video {
public:
  Video();

  void power_on();
  void reset(std::int64_t now);

  // Every line that has begun by `now`.
  void run_to(std::int64_t now);
  // When the next one does.
  [[nodiscard]] std::int64_t next_line() const { return next_line_; }

  // The U82720 at &98 and &99, the VIS at &9C to &9E.
  [[nodiscard]] std::uint8_t read(int port, std::int64_t now);
  void write(int port, std::uint8_t value, std::int64_t now);

  void render();
  [[nodiscard]] emu::VideoView view() const;

  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_.bytes; }
  [[nodiscard]] std::span<std::uint8_t> characters() { return characters_; }

  void sync_state(emu::StateArchive& archive);

private:
  // What a television shows: 51.2 us of a line, in the dots of 15 MHz, and 288 lines.
  static constexpr int kVisibleDots = 768;
  static constexpr int kVisibleLines = 288;
  static constexpr std::size_t kMemorySize = 0x20000;
  static constexpr std::size_t kCharacterSet = 0x800;
  static constexpr std::size_t kRegisters = 8;

  struct Memory {
    std::array<std::uint8_t, kMemorySize> bytes{};
    [[nodiscard]] std::uint16_t gdc_read(std::uint32_t address) const;
    void gdc_modify(std::uint32_t address, std::uint16_t data, std::uint16_t mask, int operation);
  };
  using Controller = devices::Upd7220<Memory>;

  // The CPU's cycles in one of the controller's own clocks, which are two to a word.
  [[nodiscard]] int clock_ratio() const;
  void run_controller(std::int64_t now);
  void begin_line();
  [[nodiscard]] bool in_sync() const;
  [[nodiscard]] int visible_row() const;
  void draw_line(std::uint8_t* out);
  void draw_text(std::uint8_t* out, std::uint32_t address, int raster, int dots);
  void draw_graphics(std::uint8_t* out, std::uint32_t address, int dots);
  void draw_colours(std::uint8_t* out, std::uint32_t address, int dots);
  [[nodiscard]] std::uint8_t colour_register(std::size_t index) const;

  Memory memory_;
  Controller controller_{memory_};
  std::array<std::uint8_t, kCharacterSet> characters_{};
  std::array<std::uint8_t, kRegisters> registers_{}; // the VIS's
  std::uint8_t character_ = 0;                       // the one being read or written
  std::uint8_t character_row_ = 0;

  std::int64_t synced_ = 0;           // the controller's place in the CPU's time
  std::int64_t controller_clock_ = 0; // and in its own
  int left_over_ = 0;                 // CPU cycles that don't make one of its clocks
  std::int64_t line_start_ = 0;
  std::int64_t next_line_ = 0;
  int line_ = 0; // of the field, the first of the picture being 0
  int blink_fields_ = 0;
  int blink_count_ = 0;

  std::array<std::uint8_t, static_cast<std::size_t>(kVisibleDots) * kVisibleLines> drawn_{}; // colour numbers
  std::vector<std::uint8_t> shown_;
  std::vector<std::uint32_t> framebuffer_;
};

} // namespace vitrine::cores::a5105

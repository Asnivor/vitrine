// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/text_crtc.h"
#include "emu/core.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::alphatronic {

// The alphaTronic PC's picture: an HD46505 reads 2K of characters and 2K of colours, each dot of which is one of eight.
// The BiCom graphics board lays 320 by 264 points of its own 64K over the text. A line is drawn whole when it begins.
//
// Times are the CPU's, from the start of the frame.
class Video {
public:
  enum class Standard { kPal, kNtsc, kBicom };
  static constexpr std::size_t kMemorySize = 0x1000;
  static constexpr std::size_t kGraphicsSize = 0x10000;
  static constexpr std::size_t kCharacterRomSize = 0x1000;

  explicit Video(Standard standard);

  // The CPU's cycles in a frame.
  [[nodiscard]] static int frame_cycles(Standard standard);

  void power_on();
  void reset();
  void set_characters(std::span<const std::uint8_t> rom);

  // ---- the CPU's side; each draws the lines up to now first ----
  void set_columns(int now, bool eighty, bool blank);
  void select_register(std::uint8_t value) { crtc_.select(value); }
  void write_register(int now, std::uint8_t value);
  [[nodiscard]] std::uint8_t read_register() const { return crtc_.read(); }
  [[nodiscard]] std::uint8_t read(std::uint16_t address) const { return memory_[address & (kMemorySize - 1)]; }
  void write(int now, std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }

  // The graphics board: a colour for the address in its counter, the two halves of that, and whether it is shown.
  void write_graphics(int now, int reg, std::uint8_t value);
  [[nodiscard]] std::uint8_t read_graphics(int reg) const;
  [[nodiscard]] std::span<std::uint8_t> graphics() { return graphics_; }

  [[nodiscard]] bool displaying(int now) const;
  [[nodiscard]] bool vertical_sync(int now) const;

  void end_frame();
  void set_render(bool on) { render_ = on; }
  void set_amber(bool on) { amber_ = on; }
  [[nodiscard]] emu::VideoView view() const;
  void sync_state(emu::StateArchive& archive);

private:
  struct Shape;
  [[nodiscard]] static const Shape& shape_of(Standard standard);

  void run_until(int now);
  void draw_line(int line);

  static constexpr int kWidth = 640;

  const Shape& shape_;
  const bool has_graphics_;
  std::array<std::uint8_t, kCharacterRomSize> characters_{};
  std::array<std::uint8_t, kMemorySize> memory_{};
  std::vector<std::uint8_t> graphics_;
  TextCrtc crtc_;
  std::uint16_t graphics_address_ = 0;
  std::uint8_t graphics_on_ = 0;
  std::uint8_t frame_ = 0; // for flashing characters
  bool eighty_ = false;
  bool blank_ = false;
  bool render_ = true;
  bool amber_ = false;
  int line_ = 0; // the next to draw
  std::vector<std::uint32_t> picture_;
};

} // namespace vitrine::cores::alphatronic

// SPDX-License-Identifier: GPL-3.0-or-later AND GPL-2.0-or-later
// Copyright (C) Mednafen Team
// Derived from: beetle-vb-libretro @ 3d8052cfee mednafen/vb/vip.c (how long the drawing takes, when the pending
// interrupts come)
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// The Virtual Boy's picture processor (VIP): it draws up to 32 worlds of backgrounds and objects into a pair of
// pictures, one for each eye, and shows the pair drawn before by way of two columns of LEDs and two swinging mirrors.
// Time is in the machine's clocks of 20 MHz; a frame of the mirrors takes 400,000.
class VboyVip {
public:
  static constexpr int kWidth = 384;
  static constexpr int kHeight = 224;
  static constexpr std::size_t kDots = static_cast<std::size_t>(kWidth) * kHeight;
  static constexpr int kFrameClocks = 400'000;
  static constexpr int kBrightest = 128; // a dot's light; more of it looks no brighter

  void power_on();
  // The memory keeps what it has.
  void reset();

  // The lowest nineteen bits of an even address count.
  [[nodiscard]] std::uint16_t read(std::uint32_t address) const;
  // `mask` has the bits that a write of a single byte changes; the registers take all sixteen whatever it is.
  void write(std::uint32_t address, std::uint16_t value, std::uint16_t mask = 0xFFFF);

  void advance(int clocks);
  // How long until something happens that the program can see.
  [[nodiscard]] int clocks_to_event() const;
  [[nodiscard]] bool interrupt() const { return (pending_ & enabled_) != 0; }

  // What an eye (0 the left, 1 the right) sees of the last frame: 0 to kBrightest for each dot.
  [[nodiscard]] std::span<const std::uint8_t> picture(std::size_t eye) const { return shown_[eye]; }
  // 256K: the pictures and characters, then what the worlds are made of.
  [[nodiscard]] std::span<std::uint16_t> memory() { return memory_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kGroups = kWidth / 4; // of four columns, which share an entry of the column table
  static constexpr int kRows = kHeight / 8;
  static constexpr std::size_t kWorldHalfwords = 16;

  // A block of eight lines across the picture while it is drawn, a byte for each dot.
  using Block = std::array<std::array<std::uint8_t, kWidth>, 8>;
  struct World;

  [[nodiscard]] std::uint16_t read_register(std::uint32_t address) const;
  void write_register(std::uint32_t address, std::uint16_t value);
  [[nodiscard]] std::uint16_t display_status() const;
  [[nodiscard]] std::uint16_t drawing_status() const;

  void ask(unsigned interrupt) { pending_ = static_cast<std::uint16_t>(pending_ | interrupt); }
  void handle_event();
  void begin_frame();
  // ---- drawing ----
  void begin_row();
  void end_row();
  [[nodiscard]] bool draw_worlds(std::array<Block, 2>& blocks);
  void draw_background(const World& world, std::size_t eye, Block& block) const;
  void draw_line(const World& world, std::size_t eye, int line, std::span<std::uint8_t, kWidth> dots) const;
  void draw_affine_line(const World& world, std::size_t eye, int line, std::span<std::uint8_t, kWidth> dots) const;
  void draw_objects(unsigned group, std::array<Block, 2>& blocks) const;
  // What a background has at a place, in characters.
  [[nodiscard]] std::uint16_t cell(const World& world, int column, int row) const;
  [[nodiscard]] std::uint16_t character_line(unsigned character, unsigned line) const;
  void store(const Block& block, std::size_t eye);
  // ---- the display ----
  void show_group(std::size_t eye, int group);

  std::array<std::uint16_t, 0x20000> memory_{};
  std::array<std::array<std::uint8_t, kDots>, 2> shown_{};

  std::uint16_t pending_ = 0;
  std::uint16_t enabled_ = 0;
  std::uint16_t display_control_ = 0;
  std::array<std::uint16_t, 3> brightness_{};
  std::uint16_t rest_ = 0;
  std::uint16_t frame_repeat_ = 0; // frames of the mirrors for one of the game's, less one
  bool draws_ = false;
  std::uint16_t compared_row_ = 0;
  std::array<std::uint16_t, 4> object_ends_{};
  std::array<std::uint16_t, 8> palettes_{}; // four for backgrounds, four for objects
  std::uint16_t background_ = 0;
  std::uint16_t next_background_ = 0; // what the first row still has of the one before

  int clock_ = 0;      // within the frame
  bool shows_ = false; // this frame
  int next_group_ = 0; // of both eyes', to be shown
  int game_frame_ = 0;
  std::uint8_t drawn_buffer_ = 0; // the other is shown
  bool drawing_ = false;
  bool too_slow_ = false;
  int row_ = 0;
  int row_ends_ = 0;    // clocks from now
  int row_started_ = 0; // clocks since
};

} // namespace vitrine::devices

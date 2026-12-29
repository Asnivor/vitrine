// SPDX-License-Identifier: BSD-3-Clause AND MIT AND GPL-3.0-or-later
// copyright-holders:Vas Crabb
// Copyright (c) 2024 猫大名ねこ猫
// Derived from: MAME @ db241df3f0 src/devices/cpu/upd777/upd777.h (the instructions and the registers)
// Derived from: PD777 @ 27a1daa839 source/core/PD777.cpp, GraphCommandBuffer.h and PD777Graphics.cpp (the picture, the
// inputs, the slanted edges)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew, with the time of each
// instruction on the picture's lines; docs/cassvisn.md says where it differs from either.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// NEC's uPD777 (and its sister the uPD778 and the uPD774): a processor that makes the picture and the sound of a
// television game while it runs. It has one instruction for every five periods of the colour's half frequency, 91 to a
// line, and no frame buffer: the program sends each line's sprites as the beam comes to it.
class Upd777 {
public:
  static constexpr std::size_t kWords = 0x780; // of twelve bits
  static constexpr std::size_t kPatternBytes = 0x4D0;
  static constexpr std::size_t kRam = 128;
  static constexpr int kLineSteps = 91;
  static constexpr int kLines = 262;
  static constexpr int kFrameSteps = kLineSteps * kLines;
  static constexpr int kBlankLines = 24;
  static constexpr int kRows = 60; // each of four lines, but for the last, of which there are two
  static constexpr int kDotPixels = 5;
  static constexpr int kWidth = 75 * kDotPixels;
  static constexpr int kHeight = kLines - kBlankLines;
  static constexpr int kColours = 64 + 16; // the backgrounds, and the sprites'

  Upd777() { power_on(); }
  void power_on();

  // The words and patterns are of the chip's maker, as is the choice of the characters with slanted edges.
  [[nodiscard]] std::span<std::uint16_t> program() { return std::span(program_).first(kWords); }
  [[nodiscard]] std::uint16_t word(std::uint16_t address) const { return program_[address & 0x7FF]; }
  [[nodiscard]] std::span<std::uint8_t> patterns() { return patterns_; }
  void set_slanted(std::span<const std::uint8_t> first_of_seven);

  // One instruction, also one that is skipped.
  void step();

  // ---- the pins ----
  // K7 to K1 for each value of the strobes D4 to D1, as the wires in the cartridge make it.
  void set_keys(const std::array<std::uint8_t, 16>& keys) { keys_ = keys; }
  // The row up to which a dial's input stays high.
  void set_dial(std::size_t dial, int row) { dials_[dial] = static_cast<std::uint8_t>(row); }
  void aim(int x, int y, bool trigger) {
    aim_x_ = static_cast<std::int16_t>(x);
    aim_y_ = static_cast<std::int16_t>(y);
    trigger_ = trigger;
  }
  // The keys have been asked for since this was last called.
  [[nodiscard]] bool take_polled() {
    const bool polled = polled_;
    polled_ = false;
    return polled;
  }
  // The sound pin, from 0 to kLoudest.
  static constexpr int kLoudest = 8000;
  [[nodiscard]] int sound() const { return sound_; }

  // ---- the picture ----
  [[nodiscard]] std::span<const std::uint8_t> pixels() const { return pixels_; }
  [[nodiscard]] static std::uint32_t colour(std::size_t index);

  // ---- for a debugger ----
  [[nodiscard]] static constexpr std::uint16_t after(std::uint16_t address) {
    return static_cast<std::uint16_t>((address & 0x780) |
                                      ((address << 1 | (1 ^ (address >> 5 & 1) ^ (address >> 6 & 1))) & 0x7F));
  }
  [[nodiscard]] std::uint16_t pc() const { return pc_; }
  void set_pc(std::uint16_t address) { pc_ = address & 0x7FF; }
  [[nodiscard]] bool skips() const { return skip_; }
  [[nodiscard]] std::span<std::uint8_t, 4> a() { return a_; }
  [[nodiscard]] std::uint8_t h() const { return h_; }
  [[nodiscard]] std::uint8_t l() const { return l_; }
  void set_h(std::uint8_t value) { h_ = value & 31; }
  void set_l(std::uint8_t value) { l_ = value & 3; }
  [[nodiscard]] int depth() const { return depth_; }
  [[nodiscard]] int line() const { return line_; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kListed = 12; // the sprites that a row can hold
  using Sprite = std::array<std::uint8_t, 4>;
  struct Shape;
  struct Tone {
    std::uint8_t value = 0;
    std::uint8_t count = 0;
    std::uint8_t high = 0;
  };

  [[nodiscard]] std::size_t place() const { return static_cast<std::size_t>(h_) << 2 | l_; }
  [[nodiscard]] std::uint8_t& memory() { return ram_[place()]; }
  void execute(unsigned word);
  void control(unsigned word);
  void compare(unsigned word);
  void calculate(unsigned word);
  void move(unsigned word);
  void write_output(unsigned which, std::uint8_t value);
  void take_down_sprites();
  void list_sprite();
  void end_line();
  void half_line();

  [[nodiscard]] Shape shape(const Sprite& sprite, int row) const;
  void draw_row(int row);
  void draw_layer(std::span<const Shape> shapes, int row);
  void draw_dot(int row, int dot, int slant, bool begins, std::uint8_t colour);
  void look_with_gun(int row);

  std::array<std::uint16_t, 0x800> program_{};
  std::array<std::uint8_t, kPatternBytes> patterns_{};
  std::array<bool, 128> slanted_{};
  std::array<std::uint8_t, 16> keys_{};
  std::array<std::uint8_t, 4> dials_{};
  std::int16_t aim_x_ = 0;
  std::int16_t aim_y_ = 0;
  bool trigger_ = false;

  std::array<std::uint8_t, kRam> ram_{};
  std::array<std::uint8_t, 4> a_{};
  std::array<std::uint16_t, 3> stack_{};
  std::uint8_t depth_ = 0;
  std::uint16_t pc_ = 0;
  std::uint8_t h_ = 0;
  std::uint8_t l_ = 0;
  std::uint8_t other_h_ = 0; // X4, seven bits
  std::uint8_t other_l_ = 0;
  std::uint8_t strobes_ = 0;
  std::uint8_t mode_ = 0;
  bool skip_ = false;
  bool gun_on_ = false;
  bool gun_saw_ = false;
  bool keys_in_ = false;
  bool count_in_ = false;
  bool polled_ = false;

  std::uint16_t line_ = 0;
  std::uint8_t step_ = 0;
  std::array<Sprite, kListed> listed_{};
  std::uint8_t listed_count_ = 0;

  std::array<Tone, 2> tones_{};
  std::uint32_t echo_ = 0;
  std::uint16_t echo_waits_ = 0;
  std::int32_t sound_ = 0;

  std::array<std::uint8_t, static_cast<std::size_t>(kWidth) * kHeight> pixels_{};
};

// Whether this is the start of a file with a chip's program, two bytes a word, and then its characters.
[[nodiscard]] bool is_upd777_image(std::span<const std::uint8_t> start, std::uint64_t size);

} // namespace vitrine::devices

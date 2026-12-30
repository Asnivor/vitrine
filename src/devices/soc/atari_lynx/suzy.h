// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Ignacio Sanchez
// Derived from: Gearlynx @ 142b5004f6 src/suzy.h, src/suzy.cpp, src/suzy_defines.h, src/suzy_inline.h
// Modifications: Copyright (C) 2026 Vitrine contributors

// Suzy, the Atari Lynx's sprite and arithmetic chip. While the processor sleeps, she walks a list of sprite control
// blocks in the memory and draws each sprite into it: 1 to 4 bits a dot, packed or not, scaled, stretched, tilted, and
// with its collisions noted in a second buffer. She multiplies and divides, and the buttons and the cartridge are read
// through her.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

class LynxCartridge;

class Suzy {
public:
  static constexpr int kWidth = 160;
  static constexpr int kHeight = 102;
  static constexpr std::size_t kRamSize = 0x10000;

  enum Button : unsigned { // as in the register JOYSTICK, and Pause in SWITCHES
    kA = 1U << 0,          // the outer of the two
    kB = 1U << 1,
    kOption2 = 1U << 2,
    kOption1 = 1U << 3,
    kRight = 1U << 4,
    kLeft = 1U << 5,
    kDown = 1U << 6,
    kUp = 1U << 7,
    kPause = 1U << 8
  };

  Suzy(std::span<std::uint8_t, kRamSize> ram, LynxCartridge& cartridge) : ram_(ram), cartridge_(&cartridge) {}

  void power_on();

  // ---- her registers at FC00h, by their lower byte ----
  [[nodiscard]] std::uint8_t read(std::uint8_t address);
  [[nodiscard]] std::uint8_t peek(std::uint8_t address) const;
  void write(std::uint8_t address, std::uint8_t value);

  // The display takes the memory for `stolen` ticks of 1/16 us: `ticks`, which are about to pass, become more, and the
  // answer is how many of them are hers to go on with.
  [[nodiscard]] unsigned give_bus(unsigned& ticks, unsigned stolen);
  void run(unsigned ticks, bool processor_sleeps);
  [[nodiscard]] bool can_draw() const { return busy_ && (bus_enable_ & 1) != 0; }
  // Whether she has come to the end of a list since the last call.
  [[nodiscard]] bool take_finished();

  void set_buttons(unsigned held) { buttons_ = held; }
  // The game is held the other way round: it wants the cross turned by half.
  [[nodiscard]] bool left_handed() const { return left_handed_; }
  [[nodiscard]] bool take_polled();

  void sync_state(emu::StateArchive& archive);

private:
  // The sixteen-bit registers in their order from FC00h.
  enum Register : unsigned {
    kTmpadr,
    kTiltacum,
    kHoff,
    kVoff,
    kVidbas,
    kCollbas,
    kVidadr,
    kColladr,
    kScbnext,
    kSprdline, // also the arithmetic's D and C
    kHposstrt, // B and A
    kVposstrt, // P and N
    kSprhsiz,
    kSprvsiz,
    kStretch,
    kTilt,
    kSprdoff, // H and G
    kSprvpos, // F and E
    kColloff,
    kVsizacum,
    kHsizoff,
    kVsizoff,
    kScbadr,  // M and L
    kProcadr, // K and J
    kRegisters
  };
  enum class Phase : std::uint8_t {
    kIdle,
    kScbFetch,
    kScbReload,
    kPalette,
    kQuadInit,
    kLineFetch,
    kRowBegin,
    kRowPaint,
    kRowEnd,
    kQuadEnd,
    kSprEnd,
    kScbNext
  };
  enum class Pack : std::uint8_t { kHeader, kLiteral, kRlePen, kRle };
  struct Way {
    bool left;
    bool up;
  };
  static constexpr unsigned kNoMore = ~0U;

  // ---- arithmetic ----
  void write_math(std::uint8_t address);
  [[nodiscard]] bool make_positive(Register reg);
  void multiply();
  void divide();

  // ---- the sprites, a step at a time ----
  void start();
  void finish();
  [[nodiscard]] bool pay_debt(unsigned& ticks);
  void step();
  void fetch_block();
  void reload();
  void load_palette();
  void begin_quadrants();
  void fetch_line();
  void begin_lines();
  void paint();
  void end_line();
  void time_line_end(int dx);
  void time_literal_1_end(bool partial_word, int dx);
  void time_words_end(bool partial_word);
  void time_packed_end(bool partial_word);
  void end_record();
  void end_sprite();
  void next_block();
  void next_row(int dy, bool timed);
  [[nodiscard]] Way way(bool flipped) const { return way(quadrant_, flipped); }
  [[nodiscard]] Way way(unsigned quadrant, bool flipped) const;

  [[nodiscard]] bool draw_literal(int dx);
  [[nodiscard]] bool draw_packed(int dx);
  void take_pen(std::uint8_t pen);
  [[nodiscard]] bool put_pen(int dx, int literal_bits);
  void draw_pixel(int literal_bits);
  void note_collision(int literal_bits, unsigned column, std::uint16_t offset, bool left);
  void load_bits(std::uint16_t address);
  [[nodiscard]] unsigned take_bits(int count);

  [[nodiscard]] bool is_literal() const { return (sprctl1_ & 0x80) != 0; }
  [[nodiscard]] int bits_per_pixel() const { return (sprctl0_ >> 6) + 1; }
  [[nodiscard]] int sprite_type() const { return sprctl0_ & 7; }
  [[nodiscard]] bool is_enlarged() const { return r_[kSprhsiz] > 0x0100; }
  [[nodiscard]] bool is_full_size() const { return r_[kSprhsiz] == 0x0100; }
  [[nodiscard]] bool collides() const { return !dont_collide_ && (sprcoll_ & 0x20) == 0; }
  [[nodiscard]] int signed_of(Register reg) const { return static_cast<std::int16_t>(r_[reg]); }
  [[nodiscard]] std::uint16_t word_at(std::uint16_t address) const {
    return static_cast<std::uint16_t>(ram_[address] | ram_[(address + 1U) & 0xFFFFU] << 8);
  }
  [[nodiscard]] std::uint8_t take_byte() { return ram_[r_[kTmpadr]++]; }
  [[nodiscard]] std::uint16_t take_word() {
    const std::uint16_t word = word_at(r_[kTmpadr]);
    r_[kTmpadr] = static_cast<std::uint16_t>(r_[kTmpadr] + 2);
    return word;
  }
  [[nodiscard]] std::uint8_t status() const;

  // ---- how long a row takes (suzy_timing.cpp): reading, unpacking and writing go on side by side ----
  void charge(unsigned ticks) { debt_ += ticks; }
  [[nodiscard]] unsigned give_bus_at_group(unsigned& ticks, bool expansion_grant);
  [[nodiscard]] unsigned source_window() const;
  [[nodiscard]] bool is_warm() const { return record_row_ > 0 || row_drawn_ || next_row_warm_; }
  void settle_row();
  void charge_bus(unsigned ticks);
  void time_pixels(unsigned pixels, int literal_bits);
  void time_2_bits();
  void time_3_bits();
  void time_4_bits();
  [[nodiscard]] unsigned collision_ticks() const;
  void take_back_clipped_pixel();
  void time_collisions(int dx);
  [[nodiscard]] unsigned literal_packet_ticks(bool finishing) const;
  void time_packed();
  void end_literal_run();
  void finish_packed_row();
  void clear_row();
  void begin_row(bool visible, bool drawn, bool reaches_end);
  void count_source_byte();
  [[nodiscard]] unsigned pixel_ticks(unsigned pixels, int literal_bits) const;
  void count_source_pixel(int literal_bits);
  void count_packet(bool literal, unsigned count);
  void count_output_pixel(int literal_bits);
  void count_video_pixel(int literal_bits, bool read_only);
  void count_collision(bool read_only);
  void charge_collision(unsigned ticks, int literal_bits);
  void charge_word();

  std::span<std::uint8_t, kRamSize> ram_;
  LynxCartridge* cartridge_;
  unsigned buttons_ = 0;
  bool polled_ = false;
  bool finished_ = false;

  std::array<std::uint16_t, kRegisters> r_{};
  std::uint8_t sprctl0_ = 0;
  std::uint8_t sprctl1_ = 0;
  std::uint8_t sprcoll_ = 0;
  std::uint8_t bus_enable_ = 0;
  std::uint8_t sprgo_ = 0;
  bool signed_math_ = false;
  bool accumulate_ = false;
  bool dont_collide_ = false;
  bool vertical_stretch_ = false;
  bool left_handed_ = false;
  bool unsafe_ = false;
  bool stop_ = false;
  bool math_overflow_ = false;
  bool last_carry_ = false;
  bool negative_ab_ = false;
  bool negative_cd_ = false;
  bool busy_ = false;
  unsigned math_ticks_ = 0;
  std::array<std::uint8_t, 16> pens_{};

  // ---- the sprite being drawn ----
  Phase phase_ = Phase::kIdle;
  unsigned debt_ = 0; // ticks of what is done already that still have to pass
  unsigned quadrant_ = 0;
  int record_row_ = 0; // of the rows that one line of the sprite's data makes
  int record_height_ = 0;
  std::uint8_t deepest_ = 0; // the highest number met in the collision buffer
  bool ever_on_ = false;     // a part of it was on the screen
  bool row_drawn_ = false;
  bool next_row_warm_ = false;
  bool control_line_pending_ = false;

  std::uint16_t source_at_ = 0;
  std::uint8_t source_byte_ = 0;
  int source_bit_ = -1;
  int row_x_ = 0;
  int row_repeat_ = 0; // dots still to come from the pen
  std::uint16_t row_fraction_ = 0;
  bool row_visible_ = false;
  std::uint8_t row_pen_ = 0;
  Pack pack_ = Pack::kHeader;
  unsigned pack_count_ = 0;
  std::uint8_t pack_pen_ = 0;

  // ---- the row's timing ----
  unsigned first_outputs_ = 0;          // dots of the row's first pen
  std::uint32_t screen_collisions_ = 0; // groups of eight dots, by their place on the screen
  std::uint32_t screen_collision_reads_ = 0;
  std::uint32_t collision_groups_ = 0; // the same, by their place in the row
  std::uint32_t collision_read_groups_ = 0;
  std::uint32_t video_groups_ = 0;
  std::uint32_t video_read_groups_ = 0;
  unsigned bus_ticks_ = 0;
  unsigned inner_ticks_ = 0;
  unsigned inner_base_ = 0;
  unsigned charged_ = 0;
  unsigned source_bytes_ = 0;
  unsigned source_pixels_ = 0;
  unsigned output_pixels_ = 0;
  unsigned packet_ticks_ = 0;
  unsigned builder_stall_ = 0;
  int literal_excess_ = 0;
  unsigned literal_start_ = 0;
  bool literal_run_ = false;
  bool repeat_seen_ = false;
  unsigned video_pixels_ = 0;
  unsigned video_words_ = 0;
  bool queue_primed_ = false;
  bool display_granted_ = false;
  unsigned display_ticks_ = 0; // that the display still wants
};

} // namespace vitrine::devices

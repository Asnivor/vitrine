// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/trs/vis.cpp (vis_vga_device, for the VIS's own modes), copyright-holders
// Carl

#pragma once

#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::devices {

// IBM's Enhanced Graphics Adapter and Video Graphics Array, Tseng's ET4000AX, which is a VGA with more memory and more
// modes, and Tandy's video chip and palette for the VIS, which add colours without a palette, YUV and interlace: the
// sequencer, the CRT controller, the graphics controller, the attribute controller and, from the VGA on, the palette of
// 256 colours. Written from IBM's Technical References and Tseng's data book.
//
// It draws by the character clock: what a program changes during the picture shows from the next character on. Time is
// the machine's, in ticks of its own; the machine gives the length of a dot for every clock the card has.
//
// The picture is as a monitor adjusted to the mode would show it: the displayed part and a small border, at the mode's
// own dots and lines, over the same screen in every mode.
class EgaVga {
public:
  enum class Kind : std::uint8_t { kEga, kVga, kEt4000, kTandyVis };
  // What is plugged into an EGA, which its switches say.
  enum class EgaMonitor : std::uint8_t { kEnhanced, kColor, kMonochrome };

  static constexpr std::size_t kClocks = 8;
  struct Config {
    Kind kind = Kind::kVga;
    EgaMonitor monitor = EgaMonitor::kEnhanced;
    std::size_t memory = 0x40000;                  // a power of two
    std::array<std::int64_t, kClocks> dot_ticks{}; // by the clock select bits
  };

  explicit EgaVga(const Config& config);

  void reset(std::int64_t time);
  void clear_memory();

  // Everything up to `time` is drawn. Call it before a port or the memory is used, and at next_event().
  void run_to(std::int64_t time);
  // The end of the present line: the soonest that the interrupt can change.
  [[nodiscard]] std::int64_t next_event() const { return line_start_ + line_ticks_; }

  // Ports 3B0h to 3DFh. The CRT controller answers at 3Bxh or 3Dxh, as the miscellaneous output register says.
  std::uint8_t read_port(int port);
  void write_port(int port, std::uint8_t value);
  [[nodiscard]] bool interrupt() const { return interrupt_; }

  // An address in A0000h to BFFFFh.
  [[nodiscard]] bool answers(std::uint32_t address) const {
    return address - window_start_ < window_size_ && (misc_ & 0x02) != 0;
  }
  std::uint8_t read_memory(std::uint32_t address);
  void write_memory(std::uint32_t address, std::uint8_t value);
  // Without the latches.
  [[nodiscard]] std::uint8_t peek_memory(std::uint32_t address) const;

  // The EGA's memory gives the processor one cycle in five, or three in the modes of half the width (IBM's manual, the
  // sequencer's Clocking Mode register, "Bandwidth"). The time from one such turn to the next. The four cycles of the
  // display are those of two characters of text: each has its code and attribute, and its row of dots.
  [[nodiscard]] std::int64_t processor_turn() const { return processor_turn_; }

  // For the debugger: the four planes a byte each in turn.
  [[nodiscard]] std::vector<std::uint8_t>& memory() { return memory_; }

  [[nodiscard]] std::uint32_t fields() const { return fields_; }
  [[nodiscard]] emu::VideoView video() const;
  // The length of a field in ticks, as the registers have it.
  [[nodiscard]] std::int64_t field_ticks() const;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kSideBorder = 8;
  static constexpr int kEndBorder = 6;
  static constexpr int kMostWidth = 1100;
  static constexpr int kMostHeight = 820;

  struct Place {
    std::size_t offset; // of the plane's byte group in memory_, by four
    unsigned planes;    // that the address reaches, a bit each
  };

  [[nodiscard]] bool vga() const { return kind_ != Kind::kEga; }
  [[nodiscard]] bool et4000() const { return kind_ == Kind::kEt4000; }
  [[nodiscard]] bool tandy() const { return kind_ == Kind::kTandyVis; }
  void update_timing();
  void update_window();
  void update_palette();
  void set_color(std::size_t index);
  void start_field();
  void start_line();
  void end_line();
  void draw_character();
  void fetch_text(std::uint32_t address, int x);
  void fetch_graphics(int x);
  void fetch_bytes(int x);
  void advance_row();
  // The VIS's own modes.
  [[nodiscard]] bool interlaced() const;
  [[nodiscard]] bool direct_color() const { return tandy() && (dac_type_ & 0x80) != 0; }
  [[nodiscard]] bool linear_bytes() const;
  [[nodiscard]] int dots_per_character() const;
  [[nodiscard]] std::uint32_t linear_place(std::uint32_t address, bool writing) const;
  void fetch_linear(int x);
  std::array<std::uint32_t, 4> decode_yuv(const std::array<std::uint8_t, 4>& bytes, bool first);
  void put(int x, int dots, std::uint32_t shade);
  void plot(int x, int dots, std::uint8_t color);
  void border(int from, int to);
  [[nodiscard]] bool eight_bytes() const;
  [[nodiscard]] std::uint32_t display_address(std::uint32_t counter) const;
  [[nodiscard]] Place place(std::uint32_t address, bool writing) const;
  [[nodiscard]] std::uint8_t combine(std::uint8_t value, int plane) const;
  [[nodiscard]] std::uint8_t status() const;
  [[nodiscard]] bool sense() const;
  void write_crtc(std::uint8_t value);
  [[nodiscard]] std::uint8_t read_crtc() const;
  void write_attribute(std::uint8_t value);
  void write_palette(std::uint8_t value);

  Kind kind_;
  EgaMonitor monitor_;
  std::array<std::int64_t, kClocks> dot_ticks_;
  std::vector<std::uint8_t> memory_;
  std::size_t group_mask_ = 0; // of the byte groups in memory_

  // Registers.
  std::uint8_t misc_ = 0;
  std::uint8_t feature_ = 0;
  std::uint8_t sequencer_index_ = 0, crtc_index_ = 0, graphics_index_ = 0, attribute_index_ = 0;
  std::array<std::uint8_t, 8> sequencer_{};
  std::array<std::uint8_t, 0x40> crtc_{};
  std::array<std::uint8_t, 16> graphics_{};
  std::array<std::uint8_t, 0x18> attribute_{};
  bool attribute_data_ = false; // the next write to 3C0h is of data
  std::uint8_t segment_ = 0;    // the ET4000's two banks
  std::uint8_t key_ = 0;        // and the first half of the way to its own registers
  bool unlocked_ = false;
  std::array<std::uint8_t, 256 * 3> dac_{};
  std::uint8_t dac_mask_ = 0xFF;
  std::uint8_t dac_read_ = 0, dac_write_ = 0;
  int dac_component_ = 0;
  bool dac_reading_ = false;
  std::array<std::uint8_t, 4> latches_{};
  // The VIS's: the sequencer's registers from 8 on, and what the palette makes of the bytes.
  std::array<std::uint8_t, 0x40> more_sequencer_{};
  std::uint8_t dac_type_ = 0;
  int dac_mask_reads_ = 0; // the fifth access after four reads of the mask is to dac_type_
  bool odd_field_ = false;
  int frame_line_ = 0;                             // of both fields together, for the split
  std::uint8_t yuv_y_ = 0, yuv_u_ = 0, yuv_v_ = 0; // the last ones of the group before
  bool interrupt_ = false;

  // From the registers.
  std::uint32_t window_start_ = 0xA0000, window_size_ = 0x20000;
  std::int64_t character_ticks_ = 1;
  std::int64_t processor_turn_ = 1;
  std::int64_t line_ticks_ = 1;
  int character_dots_ = 8; // on the screen: twice as many when the clock is halved
  int columns_ = 0;        // displayed, one line's and one field's
  int line_characters_ = 1;
  int shown_lines_ = 0;
  int field_lines_ = 1;
  int retrace_line_ = 0;
  int blank_line_ = 0;
  int split_line_ = 0;
  std::array<std::uint32_t, 256> colors_{}; // the DAC's, or an EGA's 64
  std::array<std::uint8_t, 16> palette_{};  // the attribute controller's 16 as an index into colors_

  // The beam.
  std::int64_t time_ = 0; // the next character's
  std::int64_t line_start_ = 0;
  int column_ = 0;
  int line_ = 0;
  int row_scan_ = 0;
  bool second_scan_ = false; // of a line that is shown twice
  std::uint32_t row_start_ = 0;
  std::uint32_t counter_ = 0;
  std::uint32_t frame_start_ = 0; // the start address, taken during the retrace
  int pan_ = 0;
  bool retrace_ = false;
  std::uint8_t last_color_ = 0;
  std::uint32_t fields_ = 0;

  // The screen.
  int width_ = 640, height_ = 400;
  int drawn_width_ = 640, drawn_height_ = 400;
  int y_ = -1; // of the present line, or outside
  std::vector<std::uint32_t> drawing_, shown_;
};

} // namespace vitrine::devices

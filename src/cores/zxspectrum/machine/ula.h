// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Machine/ULA.cs and the per-model
//               Screen classes (ZX48.Screen.cs, ZX128.Screen.cs, ZX128Plus2a.Screen.cs, Pentagon128.Screen.cs)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <vector>

namespace vitrine::cores::zx {

enum class MachineType { ZX16, ZX48, ZX128, ZX128Plus2, ZX128Plus2a, ZX128Plus3, Pentagon128 };
enum class BorderType { Full, Medium, Small, None, Widescreen };

class SpectrumBase;

// The ULA (or the Pentagon's discrete equivalent): renders the picture T-state by T-state from a
// precomputed table of what happens on each cycle of the frame, gives memory and I/O contention,
// raises the frame interrupt, and supplies the floating bus.
class Ula {
public:
  enum class RenderAction : std::uint8_t {
    None,
    Border,
    BorderAndFetchByte1,
    BorderAndFetchAttribute1,
    Shift1AndFetchByte2,
    Shift1AndFetchAttribute2,
    Shift1,
    Shift1Last,
    Shift2,
    Shift2Last,
    Shift2AndFetchByte1,
    Shift2AndFetchAttribute1,
  };
  struct RenderCycle {
    RenderAction action = RenderAction::None;
    std::uint8_t contention = 0;
    std::uint16_t byte_address = 0;
    std::uint16_t attribute_address = 0;
    int line_offset = 0;
  };

  Ula(SpectrumBase& machine, MachineType type, BorderType border);

  // Timing, per model.
  int clock_speed = 0;
  int frame_cycle_length = 0;
  int interrupt_start_time = 0;
  int interrupt_length = 0;
  int contention_offset = 0;
  int render_table_offset = 0;
  int floating_bus_offset = 0;
  int scanline_time = 0;
  int border_left_time = 0;
  int border_right_time = 0;
  int first_paper_line = 0;
  int first_paper_tstate = 0;
  bool border_4t = false;
  int border_4t_stage = 0;

  [[nodiscard]] int frame_length() const { return frame_cycle_length; }

  // One CPU cycle (or more, after contention): renders, then advances the interrupt and frame end.
  void cycle_clock(std::int64_t total_cycles);
  void render_screen(int to_cycle);
  // An RZX frame's end: the interrupt where the recording had it, not where this ULA would raise
  // it (it raises none of its own while a recording plays; see SpectrumBase::RzxMode). It is offered
  // at this one instruction boundary only, as RZX players do: taken there or lost. The rest of the
  // picture is drawn first.
  void force_frame_end();
  void read_floating_bus(int tstate, int& result, std::uint16_t port) const;
  [[nodiscard]] int contention_value(int tstate) const {
    while (tstate >= frame_cycle_length) {  // (an RZX frame can run past the ULA's)
      tstate -= frame_cycle_length;
    }
    if (tstate < 0) {
      tstate += frame_cycle_length;
    }
    return contention_by_cycle_[static_cast<std::size_t>(tstate)];
  }

  // The frame as displayed: the border cropped as BorderType asks (and optionally blended with the
  // previous frame, for gigascreen effects).
  void produce_output(bool blend);
  [[nodiscard]] const std::vector<std::uint32_t>& output() const { return output_; }
  [[nodiscard]] int output_width() const { return out_width_; }
  [[nodiscard]] int output_height() const { return out_height_; }

  void sync_state(emu::StateArchive& ar);

  // per-frame state the machine drives
  std::int64_t ula_cycle_counter = 0;
  std::int64_t last_ula_tick = 0;
  bool frame_end = false;
  int last_tstate = 0;
  int border_color = 7;
  bool flash_on = false;

private:
  void build_render_table();
  void calculate_render_item(int item, int line, int pix);
  void create_contention();
  void process_ink_paper(std::uint8_t attr);
  void calc_flash_counter();
  [[nodiscard]] std::vector<std::uint32_t> cropped() const;

  SpectrumBase& machine_;
  MachineType type_;
  BorderType border_;
  bool interrupt_raised_ = false;
  int flash_counter_ = 0;

  // geometry
  int screen_width_ = 256, screen_height_ = 192;
  int border_top_ = 48, border_bottom_ = 48, border_left_ = 48, border_right_ = 48;
  int scanline_width_ = 0;
  int buffer_width_ = 0, buffer_height_ = 0;

  std::vector<RenderCycle> renderer_;
  std::vector<int> contention_by_cycle_;
  std::vector<std::uint16_t> plus3_fb_ports_;

  // render state
  std::uint8_t fetch_b1_ = 0, fetch_a1_ = 0, fetch_b2_ = 0, fetch_a2_ = 0;
  int ink_ = 0, paper_ = 0, fetch_border_ = 0, bright_ = 0, flash_ = 0;
  std::uint32_t pal_paper_ = 0, pal_ink_ = 0;

  std::vector<std::uint32_t> screen_;  // the full bordered frame being drawn
  std::vector<std::uint32_t> output_;  // cropped (and blended) for display
  std::vector<std::uint32_t> previous_;
  int out_width_ = 0, out_height_ = 0;
};

} // namespace vitrine::cores::zx

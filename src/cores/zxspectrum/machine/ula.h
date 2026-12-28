// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b
//               src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Machine/ULA.cs and the per-model
//               Screen classes (ZX48.Screen.cs, ZX128.Screen.cs, ZX128Plus2a.Screen.cs, Pentagon128.Screen.cs)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::cores::zx {

enum class MachineType { ZX16, ZX48, ZX128, ZX128Plus2, ZX128Plus2a, ZX128Plus3, Pentagon128, Scorpion256,
                         TimexTC2048, TimexTC2068, TimexTS2068, TK90X, TK95, InvesPlus, DidaktikGama,
                         DidaktikM, DidaktikKompakt, Hobbit, AtmTurbo1, AtmTurbo2, AtmTurbo2Plus, Elwro800,
                         HC85, HC90, HC91, HC2000, HC128, Kay1024,
                         PevmByte, Leningrad, Profi, Cobra };

// Timex's machines (machine/timex.h).
[[nodiscard]] constexpr bool is_timex(MachineType type) {
  return type == MachineType::TimexTC2048 || type == MachineType::TimexTC2068 || type == MachineType::TimexTS2068;
}
// The 48K clones (machine/clones.h), and those of them with Microdigital's own ULA.
[[nodiscard]] constexpr bool is_microdigital(MachineType type) {
  return type == MachineType::TK90X || type == MachineType::TK95;
}
// Didaktik Skalica's own gate array, the T34VG1 (machine/clones.h, DidaktikM).
[[nodiscard]] constexpr bool is_didaktik_m(MachineType type) {
  return type == MachineType::DidaktikM || type == MachineType::DidaktikKompakt;
}
// ICE Felix's (machine/hc.h).
[[nodiscard]] constexpr bool is_hc(MachineType type) {
  return type == MachineType::HC85 || type == MachineType::HC90 || type == MachineType::HC91 ||
         type == MachineType::HC2000;
}
[[nodiscard]] constexpr bool is_clone48(MachineType type) {
  return is_microdigital(type) || is_didaktik_m(type) || type == MachineType::InvesPlus ||
         type == MachineType::DidaktikGama || type == MachineType::Hobbit || type == MachineType::Elwro800 ||
         is_hc(type) || type == MachineType::PevmByte || type == MachineType::Leningrad ||
         type == MachineType::Cobra;
}
// MicroART's ATM Turbos (machine/atm_turbo.h).
[[nodiscard]] constexpr bool is_atm(MachineType type) {
  return type == MachineType::AtmTurbo1 || type == MachineType::AtmTurbo2 || type == MachineType::AtmTurbo2Plus;
}
// The machines laid out as a 48K: RAM banks 0, 1 and 2 at &4000, &8000 and &C000, and no 128 paging.
[[nodiscard]] constexpr bool is_48k_layout(MachineType type) {
  return type == MachineType::ZX16 || type == MachineType::ZX48 || is_timex(type) || is_clone48(type);
}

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

  // `sixty_hertz`: Microdigital's ULA, strapped for a 60 Hz picture (the others have one frame rate each).
  Ula(SpectrumBase& machine, MachineType type, BorderType border, bool sixty_hertz = false);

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
  // The picture drawn up to where it would have been had it been drawn at every step: the frame cycle
  // of the last cycle_clock. Called before anything that changes what is drawn from then on (a memory
  // write, a port write, snow, the flash flipping), so drawing in batches gives exactly the picture
  // drawing at every step does.
  void catch_up() { render_screen(clock_frame_cycle_); }
  // A new frame: nothing drawn yet, and nowhere to catch up to until the first cycle_clock.
  void start_frame() {
    last_tstate = 0;
    clock_frame_cycle_ = 0;
  }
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

  // ULAplus (https://sinclair.wiki.zxnet.co.uk/wiki/ULAplus, as the ZX-Uno's ULA implements it).
  // Two fully decoded ports: the register (&BF3B: bits 7-6 the group, 00 palette or 01 mode; bits
  // 5-0 a palette entry) and the data (&FF3B: that entry, a GGGRRRBB colour; or the mode: bit 0 the
  // 64-colour palette on, bit 1 grayscale). Reading &BF3B gives the register, &FF3B the entry or
  // the mode. With the palette on, an attribute's FLASH and BRIGHT pick one of four 16-entry
  // tables (ink 0-7, paper 8-15) and nothing flashes; the border is the first table's paper.
  static constexpr std::uint16_t kUlaplusRegister = 0xBF3B;
  static constexpr std::uint16_t kUlaplusData = 0xFF3B;
  bool ulaplus = false;  // fitted (the sync setting)
  void ulaplus_write(std::uint16_t port, std::uint8_t value);
  [[nodiscard]] std::uint8_t ulaplus_read(std::uint16_t port) const;
  // /RESET clears the mode (back to the ULA's own colours); power-on clears the palette too.
  void ulaplus_reset(bool power_on);
  [[nodiscard]] bool ulaplus_on() const { return (ulaplus_mode_ & 1) != 0; }
  // for snapshots (SZX's PLTT): the palette, the register and the mode
  [[nodiscard]] const std::array<std::uint8_t, 64>& ulaplus_palette() const { return ulaplus_palette_; }
  [[nodiscard]] std::uint8_t ulaplus_register() const { return ulaplus_register_; }
  [[nodiscard]] std::uint8_t ulaplus_mode() const { return ulaplus_mode_; }
  void ulaplus_restore(const std::array<std::uint8_t, 64>& palette, std::uint8_t reg, std::uint8_t mode);

  // The Timex SCLD's display control register, port &FF (0, a Spectrum's picture, on every other machine). Bits 0-2:
  //   bit 0  the display file at &6000 instead of &4000
  //   bit 1  the attributes from the bitmap's own layout 8K up, one for each cell's eight pixels of a line (8x1)
  //   bit 2  512 pixels across in two colours: each cell's bitmap byte, then the byte the bits above fetch for it as
  //          an attribute (so 6 is the documented mode: the two display files' columns by turns)
  // Bits 3-5: the 512-pixel mode's ink, its paper and border the complement, both bright. Bit 6: no frame interrupt.
  static constexpr std::uint8_t kDisplayAlternate = 0x01;
  static constexpr std::uint8_t kDisplayColour8x1 = 0x02;
  static constexpr std::uint8_t kDisplay512 = 0x04;
  static constexpr std::uint8_t kInterruptOff = 0x40;
  std::uint8_t display_control = 0;
  // Pixels the picture has for each of the Spectrum's: 2 on the Timex machines, for their 512-pixel mode.
  [[nodiscard]] int pixel_scale() const { return pixel_scale_; }

  // Where a machine that draws its own picture (SpectrumBase::draw_picture) puts it: the whole bordered frame.
  struct Canvas {
    std::uint32_t* pixels = nullptr;
    int width = 0;  // in pixels, pixel_scale() to each of the Spectrum's
    int height = 0;
    int left_border = 0;  // of the Spectrum's pixels, before its 256
    int top_border = 0;   // lines, before its 192
  };
  // A colour as the picture's pixels have it.
  [[nodiscard]] static constexpr std::uint32_t rgb(std::uint32_t red, std::uint32_t green, std::uint32_t blue) {
    return 0xFF000000U | (red << 16) | (green << 8) | blue;
  }
  // One of the Spectrum's own: 0 to 7, and 8 to 15 the bright ones.
  [[nodiscard]] static std::uint32_t colour(int number);
  // The interrupt is asked for now, whether or not it reaches the processor.
  [[nodiscard]] bool interrupt_raised() const { return interrupt_raised_; }
  // The interrupt's acknowledge ends it, on a machine whose /INT is a latch the CPU clears.
  void end_interrupt();

  // ULA snow (docs/ferranti-ula.md): a refresh cycle whose I is in contended memory, at T4 = t4 (a
  // frame cycle), with refresh address R (7 bits). The ULA fetches a cell pair per 2 T-states, four
  // bytes per 8: bitmap 1, attribute 1, bitmap 2, attribute 2, starting two T-states into each
  // 8-T-state contention group. When T4 falls on the bitmap-1 fetch, the refresh's MREQ has dropped
  // /RAS before the ULA's row was on the bus: pair 1 comes from row R ((address & &FF80) | R) and,
  // /RAS held, pair 2 repeats pair 1. On the bitmap-2 fetch, /RAS can't rise between the pairs: pair 2
  // repeats pair 1. As Weiv's and MartianGirl's measurements, implemented in ESPectrum. `page` is the
  // RAM bank snowed bytes come from (-1: the screen's).
  void refresh_cycle(int t4, std::uint8_t r, int page);
  bool snow = true;  // the Settings switch (cosmetic: only the picture changes)

  // per-frame state the machine drives
  std::int64_t ula_cycle_counter = 0;
  std::int64_t last_ula_tick = 0;
  int clock_frame_cycle_ = 0;  // the frame cycle at the last cycle_clock (catch_up's target; not state)
  bool frame_end = false;
  int last_tstate = 0;
  int border_color = 7;
  // The Inves's border shows `colour` for a T-state as it takes border_color (the two bytes on its bus, one after the
  // other): "snow" in the border.
  void flash_border(int colour) { border_flash_ = colour; }
  bool flash_on = false;

private:
  void build_render_table();
  void calculate_render_item(int item, int line, int pix);
  void create_contention();
  void process_ink_paper(std::uint8_t attr);
  void render_timex(int to_cycle);
  [[nodiscard]] std::uint8_t timex_bitmap(const RenderCycle& item) const;
  [[nodiscard]] std::uint8_t timex_attribute(const RenderCycle& item) const;
  void calc_flash_counter();
  [[nodiscard]] int fetch_phase(int t) const;  // the T-state within an 8-T fetch group, or -1 outside the screen
  [[nodiscard]] std::uint8_t snow_read(std::uint16_t addr) const;
  [[nodiscard]] std::vector<std::uint32_t> cropped() const;

  SpectrumBase& machine_;
  MachineType type_;
  BorderType border_;
  bool interrupt_raised_ = false;
  int flash_counter_ = 0;
  std::uint8_t ulaplus_register_ = 0;
  std::uint8_t ulaplus_mode_ = 0;
  std::array<std::uint8_t, 64> ulaplus_palette_{};
  std::array<std::uint32_t, 64> ulaplus_argb_{};  // the palette as drawn (from the entries and the mode)
  void ulaplus_refresh();

  // geometry
  int screen_width_ = 256, screen_height_ = 192;
  int border_top_ = 48, border_bottom_ = 48, border_left_ = 48, border_right_ = 48;
  int scanline_width_ = 0;
  int pixel_scale_ = 1;
  bool own_picture_ = false;  // the machine draws it
  int buffer_width_ = 0, buffer_height_ = 0;

  std::vector<RenderCycle> renderer_;
  std::vector<int> contention_by_cycle_;
  std::vector<std::uint16_t> plus3_fb_ports_;

  // render state
  std::uint8_t fetch_b1_ = 0, fetch_a1_ = 0, fetch_b2_ = 0, fetch_a2_ = 0;
  int ink_ = 0, paper_ = 0, fetch_border_ = 0, bright_ = 0, flash_ = 0;
  std::uint32_t pal_paper_ = 0, pal_ink_ = 0;
  static constexpr int kNoFlash = -1;
  static constexpr int kFlashShown = -2;
  int border_flash_ = kNoFlash;  // flash_border's colour, until it is shown
  int timex_cell_t_ = 0;  // the frame cycle the second cell of a pair began at (always set before it is used)
  // snow: the pending effect (0 none, 1 pair 1 from row R and pair 2 repeated, 2 pair 2 repeated),
  // until the end of its fetch group; the last pair-1 bytes as fetched
  int snow_kind_ = 0;
  std::uint8_t snow_r_ = 0;
  int snow_page_ = -1;
  int snow_until_ = -1;
  std::uint8_t last_b1_ = 0, last_a1_ = 0;

  std::vector<std::uint32_t> screen_;  // the full bordered frame being drawn
  std::vector<std::uint32_t> output_;  // cropped (and blended) for display
  std::vector<std::uint32_t> previous_;
  int out_width_ = 0, out_height_ = 0;
};

} // namespace vitrine::cores::zx

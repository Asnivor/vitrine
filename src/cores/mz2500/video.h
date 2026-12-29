// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Angelo Salese
// Derived from: MAME @ db241df3f0
//               src/mame/sharp/mz2500.cpp (the text, PCG and graphics drawing and the palette registers)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::mz2500 {

// The MZ-2500's text and graphics display. MAME's screen_update draws the whole frame from the registers as
// they stand at the end of the frame: the two 16-colour graphic layers, the text/PCG/kanji layer between
// them and the CG window and TV window registers. We keep that model: the machine's memory map writes the
// TVRAM, graphics RAM, PCG and the CRTC registers here, and the core renders once per frame.
//
// The registers are the TVRAM/CRTC set at ports F4-F7 (index 0, data 1, CG mask 2, font size 3), the GDE CG
// registers at ports BC/BD (index then data, with auto-increment) and the read-modify-write window at
// 60000H, as MAME's mz2500.cpp has them.
class Video {
public:
  Video();
  void reset();

  // ---- memory windows (each offset is relative to its 8 KiB / 32 KiB bank) ----
  [[nodiscard]] std::uint8_t tvram_read(int offset) const { return tvram_[static_cast<std::size_t>(offset & 0x1FFF)]; }
  void tvram_write(int offset, std::uint8_t value) { tvram_[static_cast<std::size_t>(offset & 0x1FFF)] = value; }

  [[nodiscard]] std::uint8_t cgram_read(int offset) const { return cgram_[static_cast<std::size_t>(offset & 0x1FFFF)]; }
  void cgram_write(int offset, std::uint8_t value) { cgram_[static_cast<std::size_t>(offset & 0x1FFFF)] = value; }
  // The CPU's read-modify-write window (GDE): plane math with masks or a Pset/Replace operation.
  [[nodiscard]] std::uint8_t rmw_read(int offset) const;
  void rmw_write(int offset, std::uint8_t value);
  // The clear-buffer command in CG register 5 zeroes a layer's planes.
  [[nodiscard]] bool cg_clear_flag() const { return cg_clear_flag_ != 0; }
  void clear_cg_clear_flag() { cg_clear_flag_ = 0; }

  [[nodiscard]] std::uint8_t pcg_read(int offset) const { return pcg_[static_cast<std::size_t>(offset & 0x1FFF)]; }
  void pcg_write(int offset, std::uint8_t value) { pcg_[static_cast<std::size_t>(offset & 0x1FFF)] = value; }

  // ---- ports ----
  // Ports F4-F7: offset 0 selects a text register, 1 writes it, 2 is the CG mask, 3 the font size.
  void text_crtc_write(int offset, std::uint8_t value);
  // Ports BC/BD: CG address then CG data (auto-increment when address bit 7 is set).
  void cg_addr_write(std::uint8_t value) { cg_reg_index_ = value; }
  void cg_data_write(std::uint8_t value);
  // Ports BC-BF read the latched plane bytes; in compare mode BC/BD return the compare result and status.
  [[nodiscard]] std::uint8_t cg_latch_read(int line, bool vblank) const;
  // Port AE with the palette index in the port address's high byte: the 16 four-bit RGB colours at pens 16-31.
  void palette_4096_write(int index, std::uint8_t value);
  // The graphics palette bits chosen by OPN port A bit 2: 1 selects pens 0-15, 0 selects 16-31.
  void set_palette_select(bool original) { palette_select_ = original; }

  // PIO port A bit 5 switches the text layer between 40 and 80 columns and reconfigures the screen.
  void set_text_columns(bool wide);

  // ---- screen geometry ----
  void reconfigure();
  [[nodiscard]] int width() const { return scr_x_size_; }
  [[nodiscard]] int height() const { return scr_y_size_; }
  [[nodiscard]] emu::VideoView view() const;
  // Draws one frame with the current registers into the internal 640 by 400 buffer; display_on false
  // is MAME's screen mask (PPI PC0), which leaves the frame at pen 0.
  void render(std::span<const std::uint8_t> kanji, bool display_on);

  std::span<std::uint8_t> tvram() { return tvram_; }
  std::span<std::uint8_t> cgram() { return cgram_; }
  std::span<std::uint8_t> pcg() { return pcg_; }

  void sync_state(emu::StateArchive& archive);

private:
  static std::uint32_t rgb(int red, int green, int blue) {
    return 0xFF000000u | (static_cast<std::uint32_t>(red & 0xFF) << 16) |
           (static_cast<std::uint32_t>(green & 0xFF) << 8) | static_cast<std::uint32_t>(blue & 0xFF);
  }
  static std::uint8_t pal3bit(int value);
  static std::uint8_t pal4bit(int value);
  static int palette_256_param(int index, int param);
  void set_palette_256(int data);
  void init_palette();
  void draw_pixel(int x, int y, std::uint16_t pen, bool double_width, bool double_height);
  void draw_80x25(std::uint16_t map_addr, std::span<const std::uint8_t> kanji);
  void draw_40x25(int plane, std::uint16_t map_addr, std::span<const std::uint8_t> kanji);
  void draw_cg_screen(int priority, std::span<const std::uint8_t> kanji);
  void draw_cg4_screen(int priority);
  void draw_cg16_screen(int plane, int x_size, int priority);
  void draw_cg256_screen(int plane, int priority);
  void draw_tv_screen(std::span<const std::uint8_t> kanji);
  std::uint8_t cg_latch_compare() const;
  [[nodiscard]] std::uint8_t gfx_byte(bool kanji, int address, std::span<const std::uint8_t> kanji_rom) const;

  std::array<std::uint8_t, 0x2000> tvram_{};
  std::array<std::uint8_t, 0x20000> cgram_{};
  std::array<std::uint8_t, 0x2000> pcg_{};
  std::array<std::uint8_t, 0x100> text_reg_{};
  std::array<std::uint8_t, 0x20> cg_reg_{};
  mutable std::array<std::uint8_t, 4> cg_latch_{};
  std::array<std::uint8_t, 0x10> clut16_{};
  std::array<std::uint16_t, 0x100> clut256_{};
  std::array<std::uint32_t, 0x200> palette_{};
  std::array<std::uint32_t, 640 * 400> pixels_{};
  std::uint8_t text_reg_index_ = 0;
  std::uint8_t cg_reg_index_ = 0;
  std::uint8_t cg_mask_ = 0;
  std::uint8_t font_reg_ = 0;
  std::uint8_t cg_clear_flag_ = 0;
  bool text_columns_ = false;   // PIO PA5: 1 = 80 columns
  bool palette_select_ = false; // OPN port A bit 2: 1 = pens 0-15
  int scr_x_size_ = 320, scr_y_size_ = 400;
  int cg_vs_ = 0, cg_ve_ = 0, cg_hs_ = 0, cg_he_ = 0;
  int tv_vs_ = 0, tv_ve_ = 0, tv_hs_ = 0, tv_he_ = 0;
  int monitor_type_ = 0;
  struct Rgb {
    std::uint8_t r = 0, g = 0, b = 0;
  };
  std::array<Rgb, 16> palette4096_{};
};

} // namespace vitrine::cores::mz2500

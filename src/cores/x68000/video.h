// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Barry Rodewald, Carl
// Derived from: MAME @ db241df3f0
//               src/mame/sharp/x68k_crtc.cpp and x68k_v.cpp (the CRTC's VRAM access modes, what counts as
// transparent, and the backdrop)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::cores::x68000 {

// The machine's master time: 200 MHz ticks of 5 ns, in which 10 MHz, 16.67 MHz, 8, 5 and 4 MHz are whole numbers.
inline constexpr std::int64_t kTicksPerSecond = 200'000'000;

// The X68000's picture: the CRTC (VICON), the video controller (VSOP), the sprite controller (CYNTHIA) and their
// memories. Written from Inside X68000, chapters 3 and 4 (page numbers in the source), and MAME where that is silent.
//
// Three moments of each raster are events: its start, which is the start of horizontal sync, and the start and end of
// the displayed part. A raster is drawn when its displayed part ends; a write that changes colours or priorities part
// way along first draws what the beam has already passed.
class Video {
public:
  // The picture handed out, in 69.55 MHz clocks across and 31 kHz rasters down: a 768 x 512 screen is 1536 x 512 of it,
  // with a border round it. 512 and 256 dots are then exactly 3 and 6 pixels each.
  static constexpr int kWidth = 1632;
  static constexpr int kHeight = 544;
  // The size it has on a 4:3 monitor.
  static constexpr int kVirtualHeight = 1224;

  Video();
  void reset();

  [[nodiscard]] std::int64_t next_event() const { return next_event_; }
  void run_to(std::int64_t time);

  // Levels the MFP sees.
  [[nodiscard]] bool vertical_display() const { return vertical_display_; }
  [[nodiscard]] bool horizontal_sync() const { return horizontal_sync_; }
  [[nodiscard]] bool raster_match() const { return raster_match_; }
  // Fields finished since power-on.
  [[nodiscard]] std::uint32_t fields() const { return fields_; }

  // Bus access: `address` within each device's own area, even; `mask` the byte lanes written.
  [[nodiscard]] std::uint16_t read_graphics(std::uint32_t address) const;
  void write_graphics(std::uint32_t address, std::uint16_t value, std::uint16_t mask);
  [[nodiscard]] std::uint16_t read_text(std::uint32_t address) const;
  void write_text(std::uint32_t address, std::uint16_t value, std::uint16_t mask);
  [[nodiscard]] std::uint16_t read_crtc(std::uint32_t address) const;
  void write_crtc(std::uint32_t address, std::uint16_t value, std::uint16_t mask, std::int64_t time);
  [[nodiscard]] std::uint16_t read_controller(std::uint32_t address) const;
  void write_controller(std::uint32_t address, std::uint16_t value, std::uint16_t mask, std::int64_t time);
  [[nodiscard]] std::uint16_t read_sprites(std::uint32_t address) const;
  void write_sprites(std::uint32_t address, std::uint16_t value, std::uint16_t mask);
  void set_contrast(int level, std::int64_t time);
  void set_high_resolution_clock(bool on) { half_clocks_ = on; }

  // Whether the sprite controller is showing its memory, and so makes the CPU wait for a slot.
  [[nodiscard]] bool sprites_displayed() const { return (sprite_control(kBgControl) & 0x200) != 0; }
  [[nodiscard]] bool scans_31khz() const { return (registers_[20] & 0x10) != 0; }

  [[nodiscard]] const std::uint32_t* pixels() const { return picture_.data(); }
  // Hundredths of a hertz.
  [[nodiscard]] std::int64_t line_rate() const;
  [[nodiscard]] int lines_per_field() const { return (registers_[4] & 0x3FF) + 1; }
  // The dots and lines the program displays.
  [[nodiscard]] int displayed_width() const { return displayed_width_; }

  [[nodiscard]] std::vector<std::uint16_t>& graphics_memory() { return graphics_; }
  [[nodiscard]] std::vector<std::uint16_t>& text_memory() { return text_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum SpriteRegister { kBg0X, kBg0Y, kBg1X, kBg1Y, kBgControl, kBgHTotal, kBgHStart, kBgVStart, kBgMode };
  enum class Phase : std::uint8_t { LineStart, SyncEnd, DisplayStart, DisplayEnd, Count };
  static constexpr int kMaxDots = 1024;
  static constexpr int kSpritesPerLine = 32;

  struct SpriteHit {
    std::uint16_t x;
    std::uint16_t attributes;
    std::uint8_t row;
    std::uint8_t priority;
  };

  [[nodiscard]] std::uint16_t sprite_control(int index) const { return sprite_registers_[0x400 + static_cast<std::size_t>(index)]; }
  [[nodiscard]] int dot_divider() const;
  [[nodiscard]] std::int64_t oscillator() const { return scans_31khz() ? 69'551'990 : 38'863'630; }
  [[nodiscard]] std::int64_t dots_to_ticks(int dots) const;

  void start_line();
  void end_sync();
  void start_display();
  void end_display();
  void count_raster();
  void end_field();
  void copy_rasters();
  void clear_line();
  void draw_to(int dot);
  void draw_partial(std::int64_t time);
  void emit_line();
  [[nodiscard]] int screen_line(int raster) const;

  void find_sprites(int line);
  void draw_sprites();
  void draw_background(int plane, int x0, int x1);
  void draw_text(int x0, int x1);
  void draw_graphics(int x0, int x1);
  void compose(int x0, int x1);
  [[nodiscard]] std::uint16_t true_colour(std::uint16_t pixel) const;
  [[nodiscard]] int background_line(int raster) const;
  [[nodiscard]] int object_offset(int start) const;
  [[nodiscard]] bool interlaced() const;

  std::vector<std::uint16_t> graphics_; // 512 x 512, a word each
  std::vector<std::uint16_t> text_;     // four planes of 64K words
  std::vector<std::uint16_t> sprite_memory_;
  std::array<std::uint16_t, 0x409> sprite_registers_{};
  std::array<std::uint16_t, 24> registers_{};
  std::array<std::uint16_t, 256> graphic_palette_{};
  std::array<std::uint16_t, 256> text_palette_{};
  std::array<std::uint16_t, 3> controls_{};
  std::uint16_t operation_ = 0;
  int contrast_ = 15;
  bool half_clocks_ = false;

  std::int64_t next_event_ = 0;
  std::int64_t line_time_ = 0;
  std::int64_t line_fraction_ = 0; // in 1/oscillator ticks
  Phase phase_ = Phase::LineStart;
  int raster_ = 0;
  int field_ = 0;
  std::uint32_t fields_ = 0;
  bool vertical_display_ = false;
  bool horizontal_sync_ = false;
  bool raster_match_ = false;
  bool clearing_ = false;
  // This line's, taken at its start.
  int line_dots_ = 1104;
  int display_start_ = 0;
  int display_end_ = 0;
  int divider_ = 2;
  int drawn_ = 0;
  int displayed_width_ = 768;
  // Taken at the start of its displayed part.
  std::array<std::uint16_t, 10> scroll_{};
  std::array<std::uint16_t, 9> background_{};

  // The sprite controller works ahead: it finds a line's sprites two lines before, and reads their patterns one before.
  std::array<SpriteHit, kSpritesPerLine> hits_{};
  int hit_count_ = 0;
  std::array<std::uint16_t, kMaxDots> sprites_ready_{};
  std::array<std::uint16_t, kMaxDots> sprites_shown_{};
  bool sprites_ready_any_ = false;
  bool sprites_shown_any_ = false;

  // Scratch for the line being drawn.
  std::array<std::uint8_t, kMaxDots + 32> text_line_{};
  std::array<std::uint8_t, kMaxDots> object_line_{};
  std::array<std::uint16_t, kMaxDots> graphic_line_{};
  std::array<std::uint8_t, kMaxDots> graphic_flags_{};
  std::array<std::uint32_t, kMaxDots> output_line_{};
  std::vector<std::uint32_t> picture_;
  // Fields each row of the picture still has to live; -1 once it is black.
  std::array<std::int8_t, kHeight> row_age_{};
};

} // namespace vitrine::cores::x68000

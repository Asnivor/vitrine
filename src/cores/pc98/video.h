// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) 1999-2025, NP2 developer team
// Derived from: Neko Project II kai @ 5939e0c6d5
//               vram/maketext.c, io/crtc.c, io/cgrom.c and mem/memtram.c (the text's rows, its
// smooth
//   scrolling and the character generator's window)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/pc98/clock.h"
#include "cores/pc98/graphics_memory.h"
#include "cores/pc98/pegc.h"
#include "devices/video/upd7220/upd7220.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::pc98 {

// The character generator, laid out as the text's codes address it: `kKanji` + (code << 4) for a kanji's left half and
// 800 more for its right, then the 8x16 and 8x8 characters and the block graphics.
class CharacterGenerator {
public:
  static constexpr std::uint32_t kRight = 0x800;
  static constexpr std::uint32_t kTall = 0x80000;
  static constexpr std::uint32_t kTallBlocks = 0x81000;
  static constexpr std::uint32_t kShort = 0x82000;
  static constexpr std::uint32_t kBytes = 0x83000;

  // From the VM's character ROM (8 KB) and its two kanji sets, put together as MAME's memory region is.
  CharacterGenerator(std::span<const std::uint8_t> characters, std::span<const std::uint8_t> kanji);

  [[nodiscard]] std::uint8_t at(std::uint32_t address) const { return bytes_[address]; }
  // Only the user's own characters, JIS 7621 on, are RAM.
  void write(std::uint32_t address, std::uint8_t value) { bytes_[address] = value; }
  static bool is_user_character(int row) { return (row & 0x7E) == 0x56; }
  // Puts the BX2's battery-backed memory where the user's characters are, or takes it away again.
  void show_kept(bool shown);

  void reset();
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kUserBytes = 0x80 * 2 * 32;

  // Calls `use` with the 16 bytes of each half of each of the user's characters.
  template <typename Use>
  void for_each_user_half(Use&& use);

  std::vector<std::uint8_t> bytes_;
  std::vector<std::uint8_t> hidden_ = std::vector<std::uint8_t>(kUserBytes); // whichever of the two isn't shown
  bool kept_shown_ = false;
};

// The whole picture: the text GDC with its character display and smooth scrolling, the graphics GDC with its planes,
// the palettes and the mode registers. A line is drawn as it begins.
class Video {
public:
  static constexpr int kWidth = 640;
  static constexpr int kMaxHeight = 480;

  enum class Scan { k15kHz, k24kHz, k31kHz };

  struct Options {
    bool egc = false;
    bool gdc_5mhz = false;
    Scan scan = Scan::k24kHz;
    bool pegc = false;
  };

  Video(const Options& options, CharacterGenerator& characters);

  void reset(std::int64_t time);
  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }
  // The end of a picture, once: the VSYNC interrupt, if the program asked for it.
  bool take_vsync_interrupt();
  [[nodiscard]] std::uint32_t fields() const { return fields_; }

  // Text memory at A0000 to A4FFF.
  [[nodiscard]] std::uint8_t read_text(std::uint32_t offset) const;
  void write_text(std::uint32_t offset, std::uint8_t value);
  [[nodiscard]] std::span<std::uint8_t> text_memory() { return text_; }
  [[nodiscard]] std::span<const std::uint8_t> text_memory() const { return text_; }

  // Ports 60 to 7E and A0 to AF, by the byte.
  [[nodiscard]] std::uint8_t read_port(int port, std::int64_t time);
  void write_port(int port, std::uint8_t value, std::int64_t time);

  [[nodiscard]] GraphicsMemory& graphics() { return graphics_; }
  [[nodiscard]] const GraphicsMemory& graphics() const { return graphics_; }
  [[nodiscard]] Pegc& pegc() { return pegc_; }
  [[nodiscard]] const Pegc& pegc() const { return pegc_; }
  // Whether the PEGC has the graphics memory's addresses.
  [[nodiscard]] bool colours_256() const { return flag(k256Colours); }
  // Port 9A0: which mode is asked about, and how it is.
  void ask_mode(std::uint8_t which) { asked_mode_ = which; }
  [[nodiscard]] std::uint8_t asked_mode() const;
  // Lets the graphics GDC catch up before the CPU looks at what it draws.
  void catch_up_drawing(std::int64_t time) {
    if (graphics_gdc_.drawing()) {
      graphics_gdc_.run_to(graphics_clock(time));
    }
  }

  // Whether the picture is being drawn, when the display takes most of the video memory's time.
  [[nodiscard]] bool displaying() const { return line_ < active_lines_; }

  [[nodiscard]] int mode1() const { return mode1_; }
  [[nodiscard]] int mode2() const { return mode2_; }
  [[nodiscard]] bool sixteen_colours() const { return (mode2_ & 1) != 0; }

  [[nodiscard]] const std::uint32_t* pixels() const { return pixels_.data(); }
  [[nodiscard]] int height() const { return height_; }
  // In hundredths of a hertz, and the lines to a field.
  [[nodiscard]] std::int64_t line_rate() const;
  [[nodiscard]] int lines_per_field() const { return lines_; }
  // Port 9A8: 31.5 kHz lines, or 24.8.
  void select_31khz(bool on) { next_scan_31khz_ = on; }
  [[nodiscard]] bool selected_31khz() const { return next_scan_31khz_; }
  // Cosmetic: the dark lines of a 200-line picture on the 24.8 kHz monitor drawn as the line above.
  void fill_gaps(bool on) { fill_gaps_ = on; }

  void sync_state(emu::StateArchive& archive);

private:
  struct TextMemory {
    Video& video;
    [[nodiscard]] std::uint16_t gdc_read(std::uint32_t address) const;
    void gdc_modify(std::uint32_t address, std::uint16_t data, std::uint16_t mask, int operation);
  };

  // What one text cell shows on the lines of its row.
  struct Cell {
    std::uint32_t glyph = 0;
    std::uint8_t attribute = 0;
    bool halved = false; // a character of eight lines, each drawn twice
    bool hidden = false;
    bool joined = false; // it and the next are one character: a cursor covers both
  };

  // The character display's place on the screen, as ports 70 to 7A shape it: rows of rasters `first` to `last`, of
  // which some in the middle of the screen are scrolled up by `scroll` lines.
  struct TextScan {
    std::uint32_t row_address = 0;
    int partition = 0;
    int partition_lines = 0;
    bool partition_ended = false;
    int first = 0;
    int last = 16;
    int scroll = 0;
    int raster = 0;
    int lines_left = 0;    // before the GDC goes on to the next row
    int hold = 0;          // lines for which it waits
    int skip = 0;          // lines passed over, the top of the scrolled rows
    int scrolled_rows = 0; // still to come; negative when there are none
    int rows_above = 0;
    int rows = 0;
  };

  // The PC-9821's flip-flops behind port 6A, by the even value that clears each.
  static constexpr int k256Colours = 0x20;
  static constexpr int kPagesJoined = 0x68;
  [[nodiscard]] bool flag(int value) const { return mode_flags_[static_cast<std::size_t>(value / 2)] != 0; }

  void start_line();
  void start_field();
  void measure();
  void begin_text_field();
  // Moves the text on to the next line shown, and draws it into `text_line_`.
  void scan_text_line();
  void fetch_row();
  void draw_text_line();
  void draw_line(int y);
  void draw_256_colours(std::uint32_t first_dot, std::uint32_t* out) const;
  void update_palette();
  void write_mode2(std::uint8_t value, std::int64_t time);
  void write_palette(int port, std::uint8_t value);
  void set_graphics_clock(bool fast, std::int64_t time);
  // The glyph behind the window's even or odd bytes, or -1.
  [[nodiscard]] int window_glyph(bool odd) const;
  [[nodiscard]] std::uint8_t read_pattern() const;

  [[nodiscard]] std::int64_t dots_at(std::int64_t time) const;
  [[nodiscard]] std::int64_t text_clock(std::int64_t time) const { return dots_at(time) / 4; }
  [[nodiscard]] std::int64_t graphics_clock(std::int64_t time) const {
    return graphics_clock_base_ + (dots_at(time) - graphics_dots_base_) / (graphics_5mhz_ ? 4 : 8);
  }
  [[nodiscard]] std::int64_t dot_clock() const;
  [[nodiscard]] int sync_status(std::int64_t time) const;

  Options options_;
  CharacterGenerator& characters_;
  GraphicsMemory graphics_;
  std::array<std::uint8_t, 0x4000> text_{};
  TextMemory text_bus_{*this};
  devices::Upd7220<TextMemory> text_gdc_{text_bus_};
  devices::Upd7220<GraphicsMemory> graphics_gdc_{graphics_};

  std::uint8_t mode1_ = 0;
  std::uint16_t mode2_ = 0;
  std::array<std::uint8_t, 6> scroll_registers_{};
  int displayed_bank_ = 0;
  std::array<std::uint8_t, 4> digital_palette_{};
  std::array<std::array<std::uint8_t, 3>, 16> analogue_palette_{}; // green, red, blue
  int palette_index_ = 0;
  std::array<std::uint32_t, 16> colours_{};
  Pegc pegc_;
  std::array<std::uint8_t, 128> mode_flags_{};
  std::uint8_t asked_mode_ = 0;
  std::array<std::array<std::uint8_t, 3>, 256> palette_256_{}; // green, red, blue
  std::array<std::uint32_t, 256> colours_256_{};
  bool vsync_armed_ = false;
  bool vsync_interrupt_ = false;
  bool scan_15khz_ = false;
  bool scan_31khz_ = false;
  bool next_scan_31khz_ = false; // from the next picture

  // The character generator's ports and window.
  std::uint16_t window_code_ = 0;
  std::uint8_t window_line_ = 0;

  // The raster.
  std::int64_t line_time_ = 0;
  std::int64_t line_remainder_ = 0;
  std::int64_t line_dots_total_ = 0; // dots since power on to this line's start
  std::int64_t next_event_ = 0;
  int line_ = 0;
  int line_dots_ = 848;
  int lines_ = 440;
  int active_lines_ = 400;
  int sync_line_ = 407;
  int sync_end_ = 415;
  int text_start_ = 0;
  int graphics_start_ = 0;
  int height_ = 400;
  std::uint32_t fields_ = 0;
  bool vertical_sync_ = false;
  bool graphics_5mhz_ = false;
  std::int64_t graphics_clock_base_ = 0;
  std::int64_t graphics_dots_base_ = 0;

  TextScan text_scan_;
  std::array<Cell, 81> cells_{};
  int cursor_cell_ = -1;
  int blink_fields_ = 0;
  int blink_count_ = 0;
  bool cursor_on_ = true;
  bool blink_on_ = true;
  bool fill_gaps_ = false;
  std::array<std::uint8_t, kWidth> text_line_{}; // a colour plus 8, or 0 where the graphics show
  std::vector<std::uint32_t> pixels_;
};

} // namespace vitrine::cores::pc98

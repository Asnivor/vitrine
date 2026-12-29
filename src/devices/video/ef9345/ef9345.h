// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Daniel Coulom, Sandro Ronco
// Derived from: MAME @ db241df3f0 src/devices/video/ef9345.cpp and ef9345.h (the EF9345/TS9347 video controller)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Thomson/SGS-Thomson EF9345 (and its TS9347 variant): the video controller of the Philips VG-5000, the Matra
// Alice 32/90 and the Thomson MC10. Ported from MAME's ef9345.cpp (Daniel Coulom's DCVG5k/DCAlice code and
// Sandro Ronco's and Jean-François Del Nero's MAME device), kept as a reusable device: the host supplies the 8K
// character generator ROM and the 16K video RAM is the device's own.
//
// The CPU interface is the chip's indirect register port: an offset latch chooses one of registers R0-R7
// (bits 0-2) and whether the write executes R0 as a command (bit 3). `read`/`write` take the host's current
// time in its own ticks (`ticks_per_second` passed to the constructor), used for the busy flag (MAME's busy
// periods are multiples of 250 ns) and the 500 ms blink timer; the host calls `update_scanline` once per
// character row (every tenth scanline, with the effective scanline number, as MAME's scanline timer does).
//
// The picture is drawn as colour numbers 0-7 (the chip's three-bit colour code), one buffer of
// kMaxWidth x screen_height() pixels; the host maps them through palette() (or its own) and feeds the borders
// and the display to its monitor. In 40-column modes the screen is 336 pixels wide (42 x 8: 40 columns and the
// border margins); in 80-column modes it is 492 (82 x 6). The visible picture of the VG-5000 is the top 270
// lines of the 300-line frame.
class Ef9345 {
public:
  enum class Variant : std::uint8_t { Ef9345, Ts9347 };

  static constexpr int kMaxWidth = 492;
  static constexpr int kColumns = 40;
  static constexpr int kWidth40 = 336;  // 42 character cells of 8 pixels
  static constexpr int kWidth80 = 492;  // 82 character cells of 6 pixels
  static constexpr int kMaxHeight = 300;
  static constexpr int kVisibleHeight = 270;
  static constexpr int kHalfSecondNs = 500'000'000;
  static constexpr int kScanlineDelayNs = 104'000;

  // `charset`: the 8K character generator ROM (four 2K sets). `ticks_per_second`: the host clock that `now`
  // counts in (the CPU's Hz; the busy flag and blink times are converted from MAME's nanoseconds).
  // `screen_height`: lines in the device's frame (300 on the VG-5000, 270 on the Matra Alice).
  explicit Ef9345(std::span<const std::uint8_t> charset, std::int64_t ticks_per_second,
                  Variant variant = Variant::Ef9345, int screen_height = kMaxHeight);

  // The chip's own default palette: bit 0 blue, bit 1 green, bit 2 red (0 black, 1 blue, 2 green, 3 cyan,
  // 4 red, 5 magenta, 6 yellow, 7 white), as on the VG-5000's SCART RGB output.
  static std::array<std::uint32_t, 8> default_palette();

  // /RESET: the registers and the display state cleared (the video RAM keeps its contents).
  void reset(std::int64_t now);
  // Power-on: the video RAM filled with a fixed pattern, then reset().
  void power_on(std::int64_t now);

  // The CPU's accesses through its offset latch. `offset` is the latch's value: bits 0-2 are the register,
  // bit 3 executes R0 when writing. `now` is the host's time in ticks.
  [[nodiscard]] std::uint8_t read(int offset, std::int64_t now);
  void write(int offset, std::uint8_t data, std::int64_t now);

  // Renders the character row whose first scanline is `scanline` (MAME calls it with 0, 10, 20, ...).
  void update_scanline(int scanline, std::int64_t now);

  // The picture as colour numbers (0-7), `height()` rows of kMaxWidth pixels (use row()).
  [[nodiscard]] const std::uint8_t* row(int y) const {
    return screen_.data() + static_cast<std::size_t>(y) * kMaxWidth;
  }
  [[nodiscard]] int width() const { return screen_width_; }
  [[nodiscard]] int height() const { return screen_height_; }
  void set_palette(const std::array<std::uint32_t, 8>& palette) { palette_ = palette; }
  [[nodiscard]] const std::array<std::uint32_t, 8>& palette() const { return palette_; }
  void set_palette_colour(int index, std::uint32_t colour) { palette_[static_cast<std::size_t>(index & 7)] = colour; }

  // ---- for debuggers and tests (no side effects) ----
  [[nodiscard]] std::uint8_t reg(int r) const { return registers_[static_cast<std::size_t>(r & 7)]; }
  [[nodiscard]] std::uint8_t status() const { return state_; }
  [[nodiscard]] bool busy() const { return busy_; }
  [[nodiscard]] bool is_ts9347() const { return variant_ == Variant::Ts9347; }
  [[nodiscard]] std::span<const std::uint8_t> video_ram() const { return video_ram_; }
  [[nodiscard]] std::span<std::uint8_t> video_ram() { return video_ram_; }
  [[nodiscard]] std::uint8_t peek_video_ram(std::uint16_t address) const {
    return video_ram_[static_cast<std::size_t>(address) & (video_ram_.size() - 1)];
  }
  void poke_video_ram(std::uint16_t address, std::uint8_t value) {
    video_ram_[static_cast<std::size_t>(address) & (video_ram_.size() - 1)] = value;
  }
  // The last rendered display mode: 40 columns (24x40, 16x40 and the variable modes) or 80.
  [[nodiscard]] bool eighty_columns() const { return screen_width_ == kWidth80; }
  [[nodiscard]] std::uint8_t border_colour() const { return border_[0]; }

  void sync_state(emu::StateArchive& ar);

private:
  enum class CharMode : std::uint8_t {
    Mode24x40,  // long codes
    ModeVar40,  // variable codes
    Mode16x40,  // short codes
    Mode8x80,   // long codes
    Mode12x80,  // variable codes
  };

  [[nodiscard]] std::int64_t ticks_of_ns(std::int64_t ns) const;
  void sync_timers(std::int64_t now);
  void set_busy(std::int64_t now, std::int64_t ns);  // ns < 0: busy until the next command
  void initialise_accented_chars();
  void set_video_mode();
  [[nodiscard]] CharMode parse_video_mode() const;
  [[nodiscard]] std::uint16_t index_ram(int r) const;
  void inc_x(int r);
  void inc_y(int r);
  [[nodiscard]] std::uint8_t read_char(std::uint8_t index, std::uint16_t address) const;
  [[nodiscard]] std::uint8_t get_dial(std::uint8_t x, std::uint8_t attribute);
  void zoom(std::uint8_t* pixels, std::uint16_t mode);
  [[nodiscard]] std::uint16_t index_block(std::uint16_t x, std::uint16_t y) const;
  [[nodiscard]] std::uint16_t index_row(std::uint16_t y) const;
  struct Colours {
    std::uint8_t background = 0;
    std::uint8_t foreground = 0;
    bool underline = false;
  };
  [[nodiscard]] Colours make_colours(std::uint8_t background, std::uint8_t foreground, bool insert, bool flash,
                                     bool conceal, bool negative, bool cursor);
  void draw_char_40(const std::uint8_t* colours, std::uint16_t x, std::uint16_t y);
  void draw_char_80(const std::uint8_t* colours, std::uint16_t x, std::uint16_t y);
  void draw_border(std::uint16_t line);
  void make_char(std::uint16_t x, std::uint16_t y);
  void make_char_16x40(std::uint16_t x, std::uint16_t y);
  void make_char_24x40(std::uint16_t x, std::uint16_t y);
  void make_char_12x80(std::uint16_t x, std::uint16_t y);
  void bichrome40(std::uint8_t type, std::uint16_t address, std::uint8_t dial, std::uint16_t block,
                  std::uint16_t x, std::uint16_t y, std::uint8_t background, std::uint8_t foreground, bool insert,
                  bool flash, bool conceal, bool negative, bool underline);
  void quadrichrome40(std::uint8_t c, std::uint8_t b, std::uint8_t a, std::uint16_t x, std::uint16_t y);
  void bichrome80(std::uint8_t c, std::uint8_t a, std::uint16_t x, std::uint16_t y, bool cursor);
  void execute(std::uint8_t command);

  std::vector<std::uint8_t> charset_;  // 8K: four character sets
  std::vector<std::uint8_t> video_ram_;  // 16K
  std::vector<std::uint8_t> screen_;     // kMaxWidth x screen_height_ colour numbers
  std::array<std::uint32_t, 8> palette_;
  Variant variant_;
  int screen_width_ = kWidth40;
  int screen_height_ = kMaxHeight;
  std::int64_t ticks_per_second_ = 4'000'000;

  // timers (host ticks; absolute)
  std::int64_t now_cache_ = 0;
  std::int64_t busy_until_ = 0;
  bool busy_ = false;
  bool busy_forever_ = false;
  std::int64_t blink_next_ = 0;
  std::uint8_t blink_phase_ = 0;  // bit 0: cursor blink (1 Hz), bit 1: character flash (0.5 Hz)

  // state
  CharMode char_mode_ = CharMode::Mode24x40;
  std::array<std::uint8_t, 8> registers_{};
  std::uint8_t state_ = 0;
  std::uint8_t tgs_ = 0, mat_ = 0, pat_ = 0, dor_ = 0, ror_ = 0;  // indirect registers
  std::array<std::uint8_t, 82> border_{};
  std::uint16_t block_ = 0;
  std::array<std::uint16_t, 4> ram_base_{};
  std::array<std::uint8_t, 40> last_dial_{};
  std::uint8_t latch_c0_ = 0;
  std::uint8_t latch_m_ = 0;
  std::uint8_t latch_i_ = 0;
  std::uint8_t latch_u_ = 0;
  std::vector<std::uint8_t> accented_chars_;  // 8K: the charset with the accents composed in
};

} // namespace vitrine::devices

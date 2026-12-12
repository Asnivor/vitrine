// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright-holders: Curt Coder (MAME); Hannu Nuotio, Daniel Kahlin, Rami Rasanen, Ville-Matias Heikkila and the
//   VICE team (VICE)
// Derived from: MAME src/devices/sound/mos6560.cpp, mos6560.h @ f1a198213088393146916fac90c1a6b90476ebfb
//   (BSD-3-Clause: licenses/MAME-mos6560-BSD-3-Clause.txt) and VICE src/vic20/vic-cycle.c, vic-mem.c, vic.c,
//   vic20sound.c (github.com/VICE-Team/svn-mirror @ 24875d3b, GPL-2.0-or-later)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::devices {

class StereoSynth;

// The MOS 6560 (NTSC) and 6561 (PAL) Video Interface Chip, the VIC-20's: its picture, its four voices, its
// light pen latch and its two pot registers. It is clocked a CPU cycle at a time (its Phi1, before the CPU's
// Phi2 access); in each it may fetch one byte from its 14-bit bus and it puts out four pixels (its dot clock is
// four times the CPU's).
//
// - **The picture.** Each line is `cycles_per_line()` cycles: 71 on the 6561, 65 on the 6560; a frame 312 lines
//   (6561) or 261 (6560; 525 lines in two fields with $9000 bit 7 set: interlace). The screen origin ($9000 X in
//   4-pixel steps, $9001 Y in 2-line steps) opens the display: four cycles later the chip starts fetching, two
//   cycles a character: the video matrix byte (with its colour nibble from colour RAM, alongside) and then the
//   character generator's byte for the line, up to $9002's column count (31 NTSC, 32 PAL at most), on $9003's
//   rows of 8 or 16 lines. A character's colour bit 3 makes it multicolour (two-pixel-wide pixels: background,
//   border, the character's colour, the auxiliary colour); otherwise each bit is the character's colour or the
//   background, or the other way round when $900F bit 3 is clear (reverse). The pixels come out seven cycles
//   after the fetch began (MAME's OUTPUT_DELAY), the shift register loaded two cycles after the character
//   generator's byte; a write to $900E/$900F changes the colours from the second pixel of the next cycle, and
//   reverse from its fourth (VICE's measurements, as MAME takes them).
// - **The raster register** ($9004, and bit 7 of $9003) counts the frame's lines; on the 6560 it changes 37
//   cycles ahead of the line the chip draws, and line 0 is 32 cycles long (the last 33 counted as line 261).
// - **Sound** ($900A-$900E): three square-wave voices (bass, alto and soprano: an 8-bit Johnson shift register
//   clocked when a 7-bit up-counter overflows, the counters clocked every 16, 8 and 4 cycles) and a noise voice
//   (a 16-bit LFSR, every 2 cycles), summed and scaled by the volume through the chip's DAC (VICE's measured
//   curve). The level steps go into a StereoSynth, band-limited.
// - **Light pen** ($9006/$9007): latched once a frame at the beam's position when the LP line goes low.
// - **Pots** ($9008/$9009): the two paddles' counts, taken every 512 cycles.
class Vic6560 {
public:
  enum class Chip : std::uint8_t { Ntsc6560, Pal6561 };

  // The chip's 16K bus as 16 pages of 1K (null: nothing answers; the bus keeps what it last carried), and the
  // colour RAM (1K nibbles) whose four bits come with every fetch.
  struct Bus {
    std::array<const std::uint8_t*, 16> pages{};
    const std::uint8_t* colour = nullptr;
  };

  explicit Vic6560(Chip chip);

  void power_on();
  void set_bus(const Bus& bus) { bus_ = bus; }

  // One cycle: the chip's half of it (a fetch, four pixels, the sound).
  void tick();

  // ---- the registers ($9000-$900F) ----
  [[nodiscard]] std::uint8_t read(int reg);  // (no side effects: the chip's reads have none)
  [[nodiscard]] std::uint8_t peek(int reg) const;
  void write(int reg, std::uint8_t value);
  [[nodiscard]] const std::array<std::uint8_t, 16>& registers() const { return reg_; }

  // ---- the bus as the CPU leaves it ----
  // The CPU's access on the chip's bus (RAM at $0000-$1FFF, the character ROM and colour RAM at $8000-$9FFF):
  // the data stays on it, and is what an empty address there reads.
  void cpu_bus(std::uint8_t data, std::uint8_t colour_nibble) {
    vbus_ = data;
    vbus_high_ = colour_nibble & 0x0F;
  }
  void cpu_bus(std::uint8_t data) { vbus_ = data; }
  [[nodiscard]] std::uint8_t vbus() const { return vbus_; }
  [[nodiscard]] std::uint8_t vbus_high() const { return vbus_high_; }

  // ---- inputs ----
  // The light pen line (true while pulled low: the pen sees the beam, or joystick fire on the VIC-20).
  void set_light_pen(bool active);
  // The paddles' positions as the chip counts them (0-255; 255 with none plugged in).
  void set_pots(std::uint8_t x, std::uint8_t y) {
    pot_in_x_ = x;
    pot_in_y_ = y;
  }

  // ---- the picture ----
  [[nodiscard]] Chip chip() const { return chip_; }
  [[nodiscard]] bool pal() const { return chip_ == Chip::Pal6561; }
  [[nodiscard]] int cycles_per_line() const { return cycles_per_line_; }
  // the lines in a frame as the chip makes them (the 6560 interlaced: 263 and 262)
  [[nodiscard]] int lines_per_frame() const { return frame_lines_; }
  [[nodiscard]] int nominal_lines() const { return lines_; }
  [[nodiscard]] int frame_width() const { return 4 * cycles_per_line_; }
  // The last whole frame, a colour index (0-15) a pixel, `frame_width()` a row, `last_frame_lines()` rows: row y
  // is the chip's line y, column x its pixel 4 * (cycle - 7) + n (MAME's: the character at origin X starts at 4X).
  [[nodiscard]] const std::uint8_t* frame() const { return buffer_[draw_ ^ 1].data(); }
  [[nodiscard]] int last_frame_lines() const { return last_frame_lines_; }
  // Set once the last frame is whole (seven cycles into the next: its last pixels come out then).
  [[nodiscard]] bool take_frame_done() {
    const bool done = frame_done_;
    frame_done_ = false;
    return done;
  }
  [[nodiscard]] bool interlaced() const { return interlace_; }
  [[nodiscard]] int field() const { return field_; }
  // where the chip is: its line and its cycle in the line (0 first)
  [[nodiscard]] int line() const { return line_; }
  [[nodiscard]] int cycle() const { return cyc_; }
  // the line the raster register gives
  [[nodiscard]] int raster_line() const { return raster_line_at(cycle_count_, nullptr); }
  [[nodiscard]] std::uint64_t cycles() const { return cycle_count_; }

  // ---- sound ----
  // The level steps go to `synth` (both channels), timed by the cycles since reset_audio_clock().
  void set_synth(StereoSynth* synth) { synth_ = synth; }
  void reset_audio_clock() { audio_clock_ = 0; }
  [[nodiscard]] std::uint32_t audio_clock() const { return audio_clock_; }
  // The DAC's level for a sum of `voices_on` (0-4) at `volume` (0-15), as the synth gets it.
  [[nodiscard]] static int dac_level(int voices_on, int volume);
  // the voices' outputs now (bit 0 bass ... bit 3 noise), for a player's display
  [[nodiscard]] std::uint8_t voice_outputs() const;

  void sync_state(emu::StateArchive& ar);

private:
  static constexpr int kOutputDelay = 7;
  struct Blank {};
  Vic6560(Chip chip, Blank);  // the chip at power-on, without its picture buffers

  void open_v();
  void close_v() { area_ = kAreaDone; }
  void open_h();
  void handle_vmc();
  void count_vmc();
  void end_of_line();
  void end_of_frame();
  std::uint8_t fetch_byte(int addr);
  void fetch();
  void output_pixels();
  void trigger_light_pen();
  void sound_tick();
  [[nodiscard]] int raster_line_at(std::uint64_t cycle, int* pos) const;
  [[nodiscard]] int last_line_cycles(int line) const;

  enum : std::uint8_t { kAreaIdle, kAreaPending, kAreaDisplay, kAreaDone };
  enum : std::uint8_t { kFetchIdle, kFetchStart, kFetchMatrix, kFetchChargen, kFetchDone };

  Chip chip_;
  int cycles_per_line_, lines_, raster_offset_;
  bool ntsc_, interlace_capable_;
  Bus bus_;
  StereoSynth* synth_ = nullptr;

  std::array<std::vector<std::uint8_t>, 2> buffer_;
  int draw_ = 0;
  bool frame_done_ = false;
  int last_frame_lines_ = 0;

  std::uint64_t cycle_count_ = 0, frame_start_ = 0;
  int frame_lines_ = 0, prev_frame_lines_ = 0;
  std::array<std::uint8_t, 16> reg_{};

  // the raster
  int line_ = 0, cyc_ = 0;
  std::uint8_t area_ = kAreaIdle, fetch_state_ = kFetchIdle;
  int start_delay_ = 0, buf_offset_ = 0, text_cols_ = 0, pending_text_cols_ = 0, text_lines_ = 0;
  int char_height_ = 8, ycounter_ = 0, row_counter_ = 0;
  int vmc_ = 0, vmb_ = 0, vmc_left_ = 0;
  bool vmc_inc_ = false, vmc_wrap_inc_ = false, blank_this_line_ = true, line_was_blank_ = true;
  bool interlace_ = false;
  int field_ = 0;

  // the fetch and the shifter
  std::uint8_t vbuf_ = 0, cbuf_ = 0;
  std::array<std::uint8_t, 3> gload_{}, cload_{};
  std::array<bool, 3> load_{};
  std::uint8_t gdata_ = 0, cdata_ = 0;
  int shift_pos_ = 8;
  std::uint8_t vbus_ = 0, vbus_high_ = 0;

  // the colours as the output stage has them, and a write to $900E/$900F on its way
  std::uint8_t out_bg_ = 0, out_border_ = 0, out_aux_ = 0;
  bool out_reverse_ = false;
  int pend_reg_ = -1;
  std::uint8_t pend_data_ = 0;

  // the light pen
  bool lp_state_ = false, lp_triggered_ = false;
  std::uint64_t lp_trigger_ = ~std::uint64_t{0};
  std::uint8_t lp_x_ = 0, lp_y_ = 0, lp_extra_ = 1;

  // the pots
  std::uint8_t pot_in_x_ = 0xFF, pot_in_y_ = 0xFF, pot_x_ = 0xFF, pot_y_ = 0xFF;

  // sound
  std::uint8_t snd_div_ = 0;
  std::array<std::uint8_t, 4> snd_cnt_{}, snd_sreg_{};
  std::uint16_t noise_lfsr_ = 0;
  bool noise_lfsr0_ = false;
  int dac_index_ = 0;
  std::uint32_t audio_clock_ = 0;
};

} // namespace vitrine::devices

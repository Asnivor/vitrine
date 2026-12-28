// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: Altirra 4.40 src/Altirra/source/gtiatables.cpp (the priority logic's equations) and
//   src/Altirra/source/gtia.cpp, gtiarenderer.cpp (register timing, the player shifters, the GTIA modes),
//   GPL-2.0-or-later, Copyright (C) 2008-2010 Avery Lee

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::devices {

// Atari's CTIA and GTIA (C012295): the colour and priority logic behind ANTIC, the eight player and missile
// shifters and their collisions, the GTIA's three extra modes (16 luminances, 9 colours, 16 hues), the
// joystick triggers and the console keys. One colour clock (two per machine cycle, 228 a line) at a time,
// lazily: ANTIC puts each line's playfield into playfield() and an() ahead of the beam, and the chip renders
// up to where the beam is whenever something it shows could change (a register write, a collision read, the
// line's end). Register writes take effect a few colour clocks after the write (+1 the colours, +3 the
// graphics and sizes, +5 the positions: Altirra's measured pipeline), so they queue with their positions.
//
// The picture is the visible span of each line, colour clocks 34-221 (376 high-resolution pixels), for
// ANTIC's lines 8-247, as Atari colour values (hue << 4 | luminance), for a palette to turn into RGB.
class Gtia {
public:
  static constexpr int kFirstVisible = 34;
  static constexpr int kLastVisible = 222;  // (exclusive)
  static constexpr int kWidth = (kLastVisible - kFirstVisible) * 2;  // 376
  static constexpr int kFirstLine = 8;
  static constexpr int kLines = 240;

  // ANTIC's playfield codes: one bit per playfield colour (PF0-PF3 = 1, 2, 4, 8), PF2 for every colour
  // clock of a high-resolution line's playfield.
  static constexpr std::uint8_t kPF0 = 1, kPF1 = 2, kPF2 = 4, kPF3 = 8;

  Gtia() { reset(); }

  void reset();
  // CTIA: the 400/800's first chip, without the GTIA modes (PRIOR bits 6-7 ignored).
  void set_ctia(bool ctia) { ctia_ = ctia; }
  void set_pal(bool pal) { pal_ = pal; }

  // ---- the bus ($D000-$D01F); `x` is ANTIC's cycle in the line ----
  [[nodiscard]] std::uint8_t read(int reg, int x);
  [[nodiscard]] std::uint8_t peek(int reg) const;
  void write(int reg, std::uint8_t value, int x);

  // ---- from ANTIC ----
  // A new line: its playfield buffers cleared; `hires` for ANTIC modes 2, 3 and F; `vblank` for the lines
  // ANTIC blanks.
  void begin_line(int y, bool hires, bool vblank);
  // The rest of the line rendered, and anything queued for later moved to the next line.
  void end_line();
  // The line's ANTIC mode as decided at cycle 1 (2, 3 and F are high resolution).
  void set_hires(bool hires) { hires_ = hires; }
  // Player and missile DMA at cycle x (as GRACTL and VDELAY let it in).
  void player_dma(int index, std::uint8_t value, int x, int y);
  void missile_dma(std::uint8_t value, int x, int y);
  // The line's playfield, per colour clock (written by ANTIC, read as the line renders).
  [[nodiscard]] std::uint8_t* playfield() { return merge_.data(); }
  [[nodiscard]] std::uint8_t* an() { return an_.data(); }
  // Renders up to (not including) colour clock `cc`.
  void render_to(int cc);

  // ---- inputs ----
  // The joystick triggers (true: pressed), and the console keys: bit 0 START, 1 SELECT, 2 OPTION (1: pressed).
  void set_trigger(int i, bool pressed) { trig_[static_cast<std::size_t>(i & 3)] = pressed ? 0 : 1; }
  void set_console(std::uint8_t pressed) { console_in_ = static_cast<std::uint8_t>(~pressed & 0x0F); }
  // The speaker bit (CONSOL bit 3), for the machine's click.
  [[nodiscard]] bool speaker() const { return (console_out_ & 0x08) != 0; }
  // The console lines GTIA drives low (bits 0-2), for the XEGS keyboard and the 1200XL's LEDs.
  [[nodiscard]] std::uint8_t console_out() const { return console_out_; }

  // ---- the picture ----
  [[nodiscard]] const std::uint8_t* frame() const { return frame_.data(); }
  // The colour registers as written (for tools): COLPM0-3, COLPF0-3, COLBK, PRIOR.
  [[nodiscard]] std::uint8_t reg(int i) const { return regs_[static_cast<std::size_t>(i & 31)]; }

  void sync_state(emu::StateArchive& ar);

private:
  struct Sprite {
    std::uint8_t shift = 0, state = 0, size = 0, latch = 0;
    std::uint8_t pos = 0;
  };
  struct Change {
    std::int16_t pos = 0;
    std::uint8_t reg = 0, value = 0;
  };
  void queue(int pos, std::uint8_t reg, std::uint8_t value);
  void apply(std::uint8_t reg, std::uint8_t value);
  void set_color(int index, std::uint8_t value);
  void update_combined();
  void pixel(int cc);

  bool ctia_ = false, pal_ = false;
  std::array<std::uint8_t, 32> regs_{};  // as last written (for peek and tools)
  // the colour table: P0-3, PF0-3, BAK, black, then the 14 OR combinations (Altirra's order)
  std::array<std::uint8_t, 24> colors_{};
  std::uint8_t prior_ = 0;     // as in effect (the queue's)
  std::uint8_t vdelay_ = 0, gractl_ = 0;
  std::uint8_t console_out_ = 0, console_in_ = 0x0F;
  std::array<std::uint8_t, 4> trig_{1, 1, 1, 1}, trig_latched_{1, 1, 1, 1};
  std::array<Sprite, 8> sprites_{};  // players 0-3, missiles 4-7
  std::array<std::uint8_t, 4> p_pf_{}, p_pl_{}, m_pf_{}, m_pl_{};  // collisions

  // the line
  std::array<std::uint8_t, 232> merge_{}, an_{};
  int y_ = 0;
  bool hires_ = false, vblank_ = true;
  int rendered_ = -2;  // the next colour clock to render
  std::array<Change, 64> queue_{};
  int queued_ = 0;

  std::vector<std::uint8_t> frame_;
};

}  // namespace vitrine::devices

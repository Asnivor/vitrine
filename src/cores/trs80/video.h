// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>

namespace vitrine::cores::trs80 {

// The TRS-80's character display, drawn from the 1K of video RAM at &3C00 and the character generator.
// The Model I scans 64 cells of 6 x 12 dots (32 in the wide mode, every other cell); the Model III 64
// cells of 8 x 12 (32 in its wide mode). A character with bit 7 set is a block graphic: 2 x 3 blocks
// on the Model I (2 x 2 on the Model III). The Model I Level II display decodes only seven bits, so a
// code below &20 shows the glyph &40 above it. The stock character generator has no lower-case
// letters for the Model I's keyboard (it has glyphs, but the ROM never produces their codes).
class Video {
public:
  // (the Meritum has the Model I's cells, and twelve lines to a character in its ROM)
  enum class Machine { ModelI, ModelIII, Meritum };

  Video(Machine machine, std::span<const std::uint8_t> chargen);

  // Draws the screen; `wide` is the 32-character mode, `seven_bit` the Model I Level II's decoding.
  void render(const std::uint8_t* video_ram, bool wide, bool seven_bit, std::uint32_t* out) const;

  // The Video Genie's screen, in the Model I's cells. Its 32 columns are half of the screen, contiguous cells drawn
  // twice as wide by the Video Cut switch (the PAGE key shows the other half), not every other cell. The HT-1080Z's
  // 2K character generator has sixteen lines to a character, five dots of each from bit 7 down.
  struct GenieView {
    bool cut = false;
    bool right_half = false;
    bool capitals_only = false;  // bit 6 of the video RAM is not there
  };
  void render_genie(const std::uint8_t* video_ram, const GenieView& view, std::uint32_t* out) const;

  [[nodiscard]] int width(bool wide) const {
    return (wide ? 32 : 64) * (machine_ == Machine::ModelIII ? 8 : 6);
  }
  static constexpr int kHeight = 16 * 12;

  // The Meritum's screen: all 256 codes come from its character ROM, the block graphics too.
  void render_meritum(const std::uint8_t* video_ram, bool wide, std::uint32_t* out) const;

  // The Model 4's screen: 64 x 16 (cells of 12 lines) or 80 x 24 (of 10), either with double-width characters (every
  // other cell), from 2K of video RAM.
  struct Mode {
    bool eighty = false;
    bool wide = false;
    bool inverse = false;    // bit 7 reverses a character's cell, in place of the block graphics
    bool alternate = false;  // codes &C0-&FF from the character generator's last quarter (kana), not the one before
    std::uint16_t start = 0;
  };
  struct Shape {
    int width = 0;
    int height = 0;
  };
  static constexpr int kModel4Width = 80 * 8;
  static constexpr int kModel4Height = 24 * 10;
  [[nodiscard]] static constexpr Shape model4_shape(const Mode& mode) {
    return {(mode.eighty ? 80 : 64) * 8 / (mode.wide ? 2 : 1), mode.eighty ? 24 * 10 : 16 * 12};
  }
  void render_model4(const std::uint8_t* video_ram, const Mode& mode, std::uint32_t* out) const;

private:
  Machine machine_;
  std::span<const std::uint8_t> chargen_;
};

} // namespace vitrine::cores::trs80

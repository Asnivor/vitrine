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
  enum class Machine { ModelI, ModelIII };

  Video(Machine machine, std::span<const std::uint8_t> chargen);

  // Draws the screen; `wide` is the 32-character mode, `seven_bit` the Model I Level II's decoding.
  void render(const std::uint8_t* video_ram, bool wide, bool seven_bit, std::uint32_t* out) const;

  [[nodiscard]] int width(bool wide) const {
    return wide ? (machine_ == Machine::ModelI ? 32 * 6 : 32 * 8) : (machine_ == Machine::ModelI ? 64 * 6 : 64 * 8);
  }
  static constexpr int kHeight = 16 * 12;

private:
  Machine machine_;
  std::span<const std::uint8_t> chargen_;
};

} // namespace vitrine::cores::trs80

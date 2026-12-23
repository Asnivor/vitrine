// SPDX-License-Identifier: Unlicense AND GPL-3.0-or-later
// Derived from: MartyPC frontends' composite_new.rs @ 05c0d08 (github.com/dbalsom/martypc), Andrew Jenner's
// (reenigne's)
//   sampled chroma multiplexer algorithm, which its author put in the public domain
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::ibmpc {

// What a composite monitor or television makes of the CGA's composite output. The card builds its colour from delayed
// copies of the colour subcarrier, picked by a multiplexer whose glitches at a change of colour are part of the
// picture: the "artefact colours". Andrew Jenner sampled the multiplexer's output on a real card for every pair of
// neighbouring colours at each quarter of the subcarrier; the samples are decoded here as a monitor would.
class CompositeDecoder {
public:
  // `new_card`: the later CGA, which mixes some of red, green and blue into the luminance.
  explicit CompositeDecoder(bool new_card = false);

  // How the CGA's mode affects the signal.
  struct Mode {
    bool color_burst = true;
    bool text_80 = false; // whose colours come out turned by about ten degrees
    friend bool operator==(const Mode&, const Mode&) = default;
  };

  // Dots of the CGA's 14.31818 MHz, as RGBI numbers, to pixels. A multiple of four, from a whole colour cycle.
  void decode_line(Mode mode, std::span<const std::uint8_t> dots, std::uint32_t* pixels) const;

private:
  struct Tables {
    std::array<int, 1024> samples{}; // [left colour][right colour][quarter]
    int red_i = 0, red_q = 0, green_i = 0, green_q = 0, blue_i = 0, blue_q = 0;
  };
  [[nodiscard]] static Tables make_tables(bool new_card, Mode mode);

  std::array<Tables, 4> tables_;
};

} // namespace vitrine::cores::ibmpc

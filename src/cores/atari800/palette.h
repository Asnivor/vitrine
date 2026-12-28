// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: Altirra 4.40 src/Altirra/source/palettegenerator.cpp, gtia.cpp and gtiatables.cpp (the colour
//   generation, its default NTSC and PAL parameters and the XL's luminance ramp), GPL-2.0-or-later,
//   Copyright (C) 2008-2010 Avery Lee

#pragma once

#include <array>
#include <cstdint>

namespace vitrine::cores::atari800 {

// The GTIA's 256 colours (16 hues by 16 luminances; the normal modes use the 8 even luminances) as RGB, from the
// chip's signal: each hue a step round the colour wheel from hue 1, the luminances on the XL's measured ramp, decoded
// as an NTSC or PAL television decodes them (PAL's alternate-line averaging) and matched to sRGB. Display only.
enum class PaletteKind : std::uint8_t {
  Ntsc,           // Altirra's default NTSC (XL) colours
  NtscContemporary,  // a warmer NTSC tint (Altirra's "contemporary")
  Ntsc800,        // the 400/800's darker output
  Pal,            // Altirra's default PAL
};

[[nodiscard]] std::array<std::uint32_t, 256> atari_palette(PaletteKind kind);
// The same colours as GTIA's signal, for a TV's or monitor's decoder: each one's luma (0 black, 1 white) and its
// chroma as u and v (the subcarrier's amplitude and angle against the burst).
[[nodiscard]] std::array<std::array<float, 3>, 256> atari_signal(PaletteKind kind);

}  // namespace vitrine::cores::atari800

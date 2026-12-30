// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atari800/screen.h"

#include "cores/atari800/palette.h"
#include "devices/video/gtia/gtia.h"

namespace vitrine::cores::atari800 {

namespace {
constexpr int kWidth = devices::Gtia::kWidth;
constexpr int kLines = devices::Gtia::kLines;
} // namespace

Screen::Screen(bool pal) : pal_(pal) { picture_.assign(static_cast<std::size_t>(kWidth * kLines), 0xFF000000u); }

void Screen::add_settings(emu::SettingsSchema& schema) {
  schema.add_enum(
      "display", "TV or monitor",
      "What the Atari is plugged into: a TV through its RF modulator (composite: the luma and chroma share "
      "the signal, so on NTSC the high-resolution modes' fine detail shows the artifact colours games of the "
      "time were drawn for), a monitor on the 800's or XL's monitor socket (luma and chroma separate: sharp, "
      "no artifacts), or clean (the colours as the palette has them, no decoder).",
      "Clean", {{"TV", "TV (composite)"}, {"Monitor", "Monitor (luma and chroma)"}, {"Clean", "Clean"}});
  schema.add_enum(
      "palette", "Colours",
      "How the GTIA's 256 colours look: as an NTSC or PAL television shows them (Altirra's measured defaults), "
      "a warmer NTSC tint, or the 400/800's darker NTSC output. Automatic: NTSC or PAL as the machine is.",
      "Auto",
      {{"Auto", "Automatic"},
       {"NTSC", "NTSC"},
       {"NTSCWarm", "NTSC (contemporary)"},
       {"NTSC800", "NTSC (400/800)"},
       {"PAL", "PAL"}});
}

void Screen::configure(const emu::SettingsValues& settings) {
  auto kind = settings.get_string("palette");
  PaletteKind k = PaletteKind::Ntsc;
  if (kind == "Auto") {
    k = pal_ ? PaletteKind::Pal : PaletteKind::Ntsc;
  } else if (kind == "NTSCWarm") {
    k = PaletteKind::NtscContemporary;
  } else if (kind == "NTSC800") {
    k = PaletteKind::Ntsc800;
  } else if (kind == "PAL") {
    k = PaletteKind::Pal;
  }
  palette_ = atari_palette(k);
  const auto& display = settings.get_string("display");
  clean_ = display == "Clean";
  devices::TvDecoder::Params p;
  p.standard = pal_ ? devices::TvDecoder::Standard::Pal : devices::TvDecoder::Standard::Ntsc;
  p.input = display == "TV" ? devices::TvDecoder::Input::Composite : devices::TvDecoder::Input::LumaChroma;
  // the high-resolution pixel clock is twice the colour clock: on NTSC the colour clock is the subcarrier (two
  // pixels a cycle of it: the artifacts); PAL's subcarrier is 5/4 of its colour clock
  p.subcarrier_num = pal_ ? 5 : 1;
  p.subcarrier_den = pal_ ? 8 : 2;
  p.pixel_hz = pal_ ? 7'093'790.0 : 7'159'090.0;
  p.luma_hz = display == "TV" ? 3'200'000.0 : 5'000'000.0;
  p.chroma_hz = display == "TV" ? 900'000.0 : 1'200'000.0;
  p.delay_line = pal_;
  p.chroma_scale = 1.0f;
  decoder_.set_params(p);
  signal_ = atari_signal(k);
}

emu::VideoView Screen::view() const {
  // pixel aspect: the high-resolution pixel clock (7.16 MHz NTSC, 7.09 MHz PAL) against square pixels (12.27
  // MHz NTSC, 14.75 MHz PAL), a line two square pixels tall
  const int shown = pal_ ? kWidth * 1475 / 1418 : kWidth * 1227 / 1432;
  return {picture_.data(), kWidth, kLines, kWidth, shown, kLines, 1};
}

void Screen::draw(const std::uint8_t* frame) {
  const std::size_t dots = picture_.size();
  if (clean_) {
    for (std::size_t dot = 0; dot < dots; ++dot) {
      picture_[dot] = palette_[frame[dot]];
    }
    return;
  }
  // through the TV's or monitor's decoder: each pixel's luma and chroma as GTIA makes them
  luma_.resize(dots);
  u_.resize(dots);
  v_.resize(dots);
  for (std::size_t dot = 0; dot < dots; ++dot) {
    const auto& colour = signal_[frame[dot]];
    luma_[dot] = colour[0];
    u_[dot] = colour[1];
    v_[dot] = colour[2];
  }
  // (the colour clock divides the line exactly: the subcarrier's phase is the same at every line's start)
  decoder_.decode(luma_.data(), u_.data(), v_.data(), kWidth, kLines, kWidth, 0.0, 0.0, false, picture_.data(), kWidth);
}

} // namespace vitrine::cores::atari800

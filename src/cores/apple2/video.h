// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/tv_decoder/tv_decoder.h"
#include "emu/types.h"

#include <algorithm>
#include <array>
#include <span>
#include <string_view>

namespace vitrine::cores::apple2 {

inline constexpr unsigned kClocksPerLine = 912;
inline constexpr unsigned kCyclesPerLine = 65;
inline constexpr unsigned kLines = 262;
inline constexpr unsigned kVisibleLines = 192;
inline constexpr unsigned kMasterNumerator = 157'500'000;
inline constexpr unsigned kMasterDenominator = 11;
inline constexpr double kMasterHz = static_cast<double>(kMasterNumerator) / kMasterDenominator;
inline constexpr double kCpuHz = kMasterHz * kCyclesPerLine / kClocksPerLine;

constexpr unsigned scanner_vertical(unsigned line) { return line < 256 ? line + 0x100 : line - 6; }

// H has two successive zero counts. V counts 100 through 1FF, then FA through FF.
// The horizontal adder folds the three 64-line bands into the Apple screen layout.
constexpr std::uint16_t scanner_address(unsigned line, unsigned cycle, bool hires, bool page2, bool original) {
  const unsigned hc = (cycle + 40) % kCyclesPerLine;
  const unsigned h = 0x18 + hc - (hc >= 41);
  const unsigned v = scanner_vertical(line);
  const unsigned row = ((v >> 3) & 7) << 7;
  const unsigned slot = (0x68 + (h & 0x38) + ((v >> 6) & 3) * 40) & 0x78;
  const unsigned addr = row | slot | (h & 7);
  if (hires) {
    return static_cast<std::uint16_t>((page2 ? 0x4000 : 0x2000) | ((v & 7) << 10) | addr);
  }
  return static_cast<std::uint16_t>((page2 ? 0x800 : 0x400) | (original && cycle < 25 ? 0x1000 : 0) | addr);
}

class Video {
public:
  static constexpr unsigned kLeft = 96;
  static constexpr unsigned kTop = 24;
  static constexpr unsigned kWidth = 560 + kLeft * 2;
  static constexpr unsigned kHeight = 240;

  Video() {
    devices::TvDecoder::Params params;
    params.input = devices::TvDecoder::Input::Composite;
    params.subcarrier_num = 1;
    params.subcarrier_den = 4;
    params.pixel_hz = kMasterHz;
    params.chroma_scale = 1.25f;
    decoder_.set_params(params);
    // Allocate decoder scratch space before the first emulated frame.
    decoder_.decode(signal_.data(), zero_.data(), zero_.data(), kWidth, 1, kWidth, 0.0, 0.0, false, image_.data(),
                    kWidth);
    image_.fill(0xff000000);
  }

  void settings(std::string_view colour) {
    colour_ = colour == "NTSC";
    phosphor_ = colour == "Green" ? 0xff44ff60 : colour == "Amber" ? 0xffffb044 : 0xffffffff;
  }

  void cell(unsigned line, unsigned column, std::uint8_t main, std::uint8_t aux, bool text, bool hires, bool wide,
            bool alternate, bool later, bool flash, std::span<const std::uint8_t> font, bool all_codes = false) {
    const auto start = (line + kTop) * kWidth + column * 14 + kLeft;
    if (text) {
      const auto glyph = [&](std::uint8_t code) {
        if (!later) {
          // The Pravetz's generator has a character for every code; the II's repeats its 64.
          const auto bits = font[(all_codes ? code : code & 63) * 8u + (line & 7)];
          return (code < 0x40 || (code < 0x80 && flash)) ? bits ^ 127 : bits;
        }
        unsigned index = code;
        if (!alternate && code >= 0x40 && code < 0x80) {
          index = (code & 63) | (flash ? 0 : 0x80);
        }
        return font[index * 8 + (line & 7)] ^ 127;
      };
      const unsigned first = glyph(wide ? aux : main);
      const unsigned second = wide ? glyph(main) : 0;
      for (unsigned dot = 0; dot < 14; ++dot) {
        const unsigned value = !wide || dot < 7 ? first : second;
        put(start + dot, (value >> (wide ? dot % 7 : dot / 2)) & 1, false);
      }
      delayed_ = false;
      return;
    }

    if (hires && !wide) {
      const bool delay = (main & 0x80) != 0;
      for (unsigned dot = 0; dot < 14; ++dot) {
        const bool high = delay && dot == 0 ? delayed_ : ((main >> ((dot - delay) / 2)) & 1) != 0;
        put(start + dot, high, colour_burst_);
      }
      delayed_ = (main & 0xc0) == 0xc0;
      if (column == 39 && delayed_)
        put(start + 14, true, colour_burst_);
      return;
    }

    delayed_ = false;
    if (hires) {
      const unsigned bits = (aux & 127) | ((main & 127) << 7);
      for (unsigned dot = 0; dot < 14; ++dot) {
        put(start + dot, (bits >> dot) & 1, true);
      }
    } else {
      const unsigned shift = (line & 4) != 0 ? 4 : 0;
      const unsigned main_colour = (main >> shift) & 15;
      const unsigned aux_colour = (aux >> shift) & 15;
      for (unsigned dot = 0; dot < 14; ++dot) {
        const unsigned value = wide && dot < 7 ? ((aux_colour << 1) | (aux_colour >> 3)) & 15 : main_colour;
        put(start + dot, (value >> ((column * 14 + dot) & 3)) & 1, true);
      }
    }
  }

  void start_line() { delayed_ = false; }
  // Whether high resolution comes with the colour burst: the MPF-II has a switch for it.
  void burst(bool on) { colour_burst_ = on; }

  void render() {
    const bool composite = colour_ && std::ranges::any_of(burst_, [](bool burst) { return burst; });
    if (composite) {
      // There are 228 subcarrier periods per scanline. Text disables the burst.
      decoder_.decode(signal_.data(), zero_.data(), zero_.data(), kWidth, kHeight, kWidth,
                      -static_cast<double>(kLeft) / 4.0 - 0.125, 0.0, false, image_.data(), kWidth);
      for (std::size_t i = 0; i < image_.size(); ++i) {
        if (!burst_[i])
          image_[i] = signal_[i] > 0 ? 0xffffffff : 0xff000000;
      }
    } else {
      for (std::size_t i = 0; i < image_.size(); ++i) {
        image_[i] = signal_[i] > 0 ? phosphor_ : 0xff000000;
      }
    }
    // The delayed high-resolution dot can spill into the right border.
    for (unsigned line = 0; line < kVisibleLines; ++line) {
      put((line + kTop) * kWidth + kLeft + 560, false, false);
    }
  }

  // What a card's own picture is drawn in.
  [[nodiscard]] std::uint32_t text_colour() const { return phosphor_; }

  [[nodiscard]] emu::VideoView view() const {
    // 240 NTSC lines displayed at 480 lines, sampled at the master clock.
    return {image_.data(), kWidth, kHeight, kWidth, 644, 480};
  }

private:
  void put(std::size_t index, bool level, bool burst) {
    signal_[index] = level ? 1.0f : 0.0f;
    burst_[index] = burst;
  }

  bool delayed_ = false, colour_ = true, colour_burst_ = true;
  std::uint32_t phosphor_ = 0xffffffff;
  std::array<float, kWidth * kHeight> signal_{}, zero_{};
  std::array<bool, kWidth * kHeight> burst_{};
  std::array<std::uint32_t, kWidth * kHeight> image_{};
  devices::TvDecoder decoder_;
};

} // namespace vitrine::cores::apple2

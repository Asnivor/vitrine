// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/tv_decoder/tv_decoder.h"
#include "emu/core.h"
#include "emu/settings.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::cores::atari800 {

// GTIA's picture as the television or the monitor shows it, by the settings "display" and "palette". The computers and
// the 5200 share it.
class Screen {
public:
  explicit Screen(bool pal);

  static void add_settings(emu::SettingsSchema& schema);
  void configure(const emu::SettingsValues& settings);

  // GTIA's frame of colour numbers.
  void draw(const std::uint8_t* frame);
  [[nodiscard]] emu::VideoView view() const;

private:
  bool pal_;
  bool clean_ = false;
  std::array<std::uint32_t, 256> palette_{};
  std::array<std::array<float, 3>, 256> signal_{}; // each colour's luma and chroma (u, v), for the decoder
  devices::TvDecoder decoder_;
  std::vector<float> luma_, u_, v_;
  std::vector<std::uint32_t> picture_;
};

} // namespace vitrine::cores::atari800

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace vitrine::cores::psion2 {

enum class Display : std::uint8_t { OneLine, TwoLines, FourLines };

struct Model {
  std::string_view id; // the setting's value
  std::string_view label;
  std::string_view default_rom;
  std::size_t ram;
  std::uint16_t ram_base;
  Display display;

  [[nodiscard]] bool first() const { return display == Display::OneLine; } // the Organiser I
};

struct Rom {
  std::string_view model;
  std::string_view version; // the setting's value
  const char* label;
  const char* firmware;
  const char* sha1;
  std::size_t size;
};

struct Font {
  const char* firmware;
  const char* label;
  const char* sha1;
};

inline constexpr Font kStandardFont = {"psion2.font", "HD44780 character generator (hd44780_a00.bin)",
                                       "65cf075a988cdcbb316b9afdd0529b374a1a65ec"};
inline constexpr Font kFourLineFont = {"psion2.font.lz", "LZ character generator (psion_lz_charset.bin)",
                                       "aef544548b783d608a7d55456f6c46f421a11ed7"};

[[nodiscard]] std::span<const Model> models();
[[nodiscard]] const Model& find_model(std::string_view id); // throws std::runtime_error
[[nodiscard]] std::span<const Rom> roms();
// That version for the model, or the model's usual one if it was never made for it.
[[nodiscard]] const Rom& find_rom(const Model& model, std::string_view version);

} // namespace vitrine::cores::psion2

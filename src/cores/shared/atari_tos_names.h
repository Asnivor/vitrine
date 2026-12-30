// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace vitrine::cores {

/// What a TOS image is, in words: "Atari TOS 1.04, German" for version "104" and "de", "EmuTOS 1.4 (free), 192K,
/// French" for "emutos". Without a language where the image has them all.
inline std::string tos_name(std::string_view version, std::string_view language, std::uint32_t size) {
  static constexpr std::array<std::pair<std::string_view, std::string_view>, 10> kLanguages{{{"us", "English (US)"},
                                                                                             {"uk", "English (UK)"},
                                                                                             {"de", "German"},
                                                                                             {"fr", "French"},
                                                                                             {"se", "Swedish"},
                                                                                             {"sg", "Swiss German"},
                                                                                             {"es", "Spanish"},
                                                                                             {"nl", "Dutch"},
                                                                                             {"it", "Italian"},
                                                                                             {"pl", "Polish"}}};
  std::string name = version == "emutos"
                         ? "EmuTOS 1.4 (free), " + std::to_string(size / 1024) + "K"
                         : "Atari TOS " + std::string(version.substr(0, 1)) + "." + std::string(version.substr(1));
  for (const auto& [id, words] : kLanguages) {
    if (id == language) {
      name += ", " + std::string(words);
    }
  }
  return name;
}

} // namespace vitrine::cores

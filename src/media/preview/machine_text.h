// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Text as each machine keeps it, turned into this computer's (UTF-8).
namespace vitrine::media {

enum class Characters : std::uint8_t { Ascii, Latin, Pc, Mac, Petscii, Atascii, Apple, Spectrum, Bbc, Zx81 };

// What is known of a file besides its bytes. `system`: the filing system's name. `machines`: the image's (registry/).
struct FileAbout {
  std::string name, kind, system, machines;
  [[nodiscard]] bool for_machine(std::string_view machine) const;
};
[[nodiscard]] Characters characters_of(const FileAbout& about);
[[nodiscard]] const char* name_of(Characters set);

// One character; what can't be shown is "{C3}". Ends of lines and tabs are too, except in lines().
[[nodiscard]] std::string character(std::uint8_t byte, Characters set);
// Whether nearly all of it can be printed.
[[nodiscard]] bool is_text(std::span<const std::uint8_t> data, Characters set);
// At most `most` lines, those longer than `width` in parts.
[[nodiscard]] std::vector<std::string> text_lines(std::span<const std::uint8_t> data, Characters set, std::size_t most,
                                                  std::size_t width = 100);

} // namespace vitrine::media

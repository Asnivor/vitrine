// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/memory_card/psx/psx_card.h"
#include "emu/services.h"

#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// What the PlayStation and the PocketStation have in common about the files of their memory cards.
namespace vitrine::cores {

inline const std::vector<std::string> kPsxCardExtensions = {"mcr", "mcd", "mc",  "gme", "mem", "vgs", "vmp",
                                                            "psm", "ps",  "ddf", "srm", "mcs", "psx", "psv"};

inline void check_psx_card(std::span<const std::uint8_t> file, const std::string& /*name*/) {
  if (devices::psx_card_file(file, file.size()) == devices::PsxCardFile::None) {
    throw std::runtime_error("This is neither a PlayStation memory card nor a save from one.");
  }
}

// `card` as the kind of file that `file` is, or as a plain card where that is a single save or signed.
inline emu::MediaBay::Written psx_card_as_file(std::span<const std::uint8_t> file, std::string_view name,
                                               std::span<const std::uint8_t> card) {
  using devices::PsxCardFile;
  const auto kind = devices::psx_card_file(file, file.size());
  auto image = devices::psx_card_file_of(kind, card, file);
  if (image.empty()) {
    return {{card.begin(), card.end()}, "mcr", !file.empty()};
  }
  std::string extension;
  for (const char c : name.substr(name.find_last_of('.') + 1)) {
    extension += c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
  }
  if (name.find('.') == std::string_view::npos || extension.size() > 3) {
    extension = kind == PsxCardFile::DexDrive ? "gme" : kind == PsxCardFile::GameStation ? "mem" : "mcr";
  }
  return {std::move(image), std::move(extension)};
}

} // namespace vitrine::cores

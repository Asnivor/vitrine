// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/preview/machine_text.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::media {

struct Listing {
  std::string language; // "Commodore BASIC"
  std::vector<std::string> lines;
  bool more = false;   // there are lines after these
  std::string problem; // "it is damaged after line 100"
};

// A BASIC program listed as its machine would, from the file as the disk or the tape has it. Nothing if it isn't one
// Vitrine knows; `about` says which to expect, and the program's own structure has to agree.
[[nodiscard]] std::optional<Listing> list_basic(std::span<const std::uint8_t> file, const FileAbout& about,
                                                std::size_t most = 5000);

} // namespace vitrine::media

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/filesystems/filing_system.h"
#include "media/registry/formats.h"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::media {

// Something a file says of itself: {"title", "Lemmings"}, {"PC", "8000"}.
struct Fact {
  std::string name, value;
};

// What is in a file that isn't a disk, a tape or a CD.
struct Contents {
  std::unique_ptr<FilingSystem> files; // its parts, each as a file; null: none
  std::vector<Fact> facts;
  std::string problem; // for the user, when it isn't whole
};

// `name`: the file's own, for the formats that need it. May throw what a format's reader throws.
[[nodiscard]] Contents open_contents(const Format& format, std::span<const std::uint8_t> data, std::string_view name);

// One for each kind of file (Format::kind).
[[nodiscard]] Contents open_archive(const Format& format, std::span<const std::uint8_t> data);
[[nodiscard]] Contents open_cartridge(const Format& format, std::span<const std::uint8_t> data, std::string_view name);
[[nodiscard]] Contents open_snapshot(const Format& format, std::span<const std::uint8_t> data);
[[nodiscard]] Contents open_music(const Format& format, std::span<const std::uint8_t> data, std::string_view name);
[[nodiscard]] Contents open_program(const Format& format, std::span<const std::uint8_t> data, std::string_view name);

} // namespace vitrine::media

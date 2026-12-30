// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices {
class DiskImage;
}

namespace vitrine::cores::specnext {

// A .nex program is put on an SD card of its own, with the files that came with it, so that it finds them.

[[nodiscard]] bool is_card_image(std::span<const std::uint8_t> bytes);
// nullopt if there is no .nex among the files. The one that is nearest to the root starts.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> card_with(std::span<const emu::NamedFile> files);
// The path of the program that a card made so starts, or empty.
[[nodiscard]] std::string program_on(const devices::DiskImage& card);

} // namespace vitrine::cores::specnext

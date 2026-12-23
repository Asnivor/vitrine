// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/contents/contents.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/source.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::media {

// The disks of a machine or two each, by the registry's id of the format. Most give their sectors; those that have none
// that Vitrine can lay out give their files at once.
struct OddDisk {
  std::shared_ptr<const Source> sectors; // null: `files` has them, if there are any
  std::optional<FluxLayout> layout;
  std::unique_ptr<FilingSystem> files;
  std::vector<Fact> facts;
  std::string problem;
};
[[nodiscard]] bool is_odd_disk(std::string_view format);
// `name` says which of a machine's formats it is, where nothing else does. Throws std::runtime_error.
[[nodiscard]] OddDisk open_odd_disk(std::string_view format, std::span<const std::uint8_t> data, std::string_view name);

} // namespace vitrine::media

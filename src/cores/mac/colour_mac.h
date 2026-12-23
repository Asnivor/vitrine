// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <cstddef>
#include <memory>
#include <span>
#include <string_view>

namespace vitrine::cores::mac2 {

// A ROM that these machines ask the host for, as the firmware "mac.<file>".
struct RomFile {
  const char* file;
  const char* description;
  const char* sha1;
  std::size_t size;
};
[[nodiscard]] std::span<const RomFile> rom_files();

// Whether the `model` setting names one of these: the Macintosh II, IIx, IIcx and SE/30.
[[nodiscard]] bool has_model(std::string_view model);
[[nodiscard]] std::unique_ptr<emu::Core> create(const emu::CoreCreateParams& params);

} // namespace vitrine::cores::mac2

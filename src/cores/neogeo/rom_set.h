// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// A cartridge for the Neo Geo is a dozen ROMs. In one file they are a ".neo" (TerraOnion's); MAME's archives have them
// as they are on the boards, some of them scrambled. This makes the first of the second.

#pragma once

#include "emu/services.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::neogeo {

// A ".neo" file: 4096 bytes that say how much there is of each kind, and then the ROMs, one kind after the other.
struct NeoFile {
  static constexpr std::size_t kHeadSize = 0x1000;

  std::uint32_t number = 0; // the cartridge's, in decimal digits: 201h is NGH-201
  std::span<const std::uint8_t> program;
  std::span<const std::uint8_t> characters;
  std::span<const std::uint8_t> sound_program;
  std::span<const std::uint8_t> samples_a;
  std::span<const std::uint8_t> samples_b; // the same as the others if the cartridge doesn't tell them apart
  std::span<const std::uint8_t> graphics;

  // Throws std::runtime_error for what isn't one.
  static NeoFile parse(std::span<const std::uint8_t> image);
};

// The files of an archive as a ".neo", put right. Nothing if they aren't a Neo Geo's cartridge.
std::optional<std::vector<std::uint8_t>> neo_from_set(std::span<const emu::NamedFile> files);

} // namespace vitrine::cores::neogeo

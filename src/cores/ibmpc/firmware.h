// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <cstdint>
#include <initializer_list>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::ibmpc {

enum class Model : std::uint8_t {
  kPc5150,
  kXt5160,
  kPcjr,
  kTandy1000Sx,
  kTandy1000Hx,
  kPc1512,
  kAt5170,
  kAt286,
  kAt386,
  kAt486
};

[[nodiscard]] Model model_from(std::string_view name);
[[nodiscard]] constexpr bool is_tandy(Model model) {
  return model == Model::kTandy1000Sx || model == Model::kTandy1000Hx;
}

[[nodiscard]] constexpr bool is_amstrad(Model model) { return model == Model::kPc1512; }

// The PC AT and what is built like it.
[[nodiscard]] constexpr bool is_at(Model model) { return model >= Model::kAt5170; }

// Which setting has the display adapter of one of those: the AT had more to choose from than the PCs after it.
[[nodiscard]] constexpr const char* at_video_setting(Model model) {
  return model == Model::kAt5170 ? "video_5170" : "video_at";
}

// A ROM and where the machine has it.
struct RomImage {
  std::uint32_t address = 0;
  std::vector<std::uint8_t> bytes;
};

struct RomSet {
  std::vector<RomImage> images;
  std::vector<std::uint8_t> characters; // the character generator of the display adapter or the board
};

[[nodiscard]] std::span<const emu::FirmwareRequirement> firmware_files();
// Throws std::runtime_error naming the file that is missing.
[[nodiscard]] RomSet load_roms(Model model, const emu::CoreCreateParams& params);

} // namespace vitrine::cores::ibmpc

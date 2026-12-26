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
  kTandy1000Tx,
  kTandy1000Tl,
  kTandy1000Sl2,
  kPc1512,
  kPc1640,
  kM24,
  kEs1840,
  kEs1841,
  kEs1845,
  kIskra1030,
  kIskra1031,
  kTo16,
  kAt5170,
  kAt286,
  kAt386,
  kAt486
};

[[nodiscard]] Model model_from(std::string_view name);
[[nodiscard]] constexpr bool is_tandy(Model model) {
  return model >= Model::kTandy1000Sx && model <= Model::kTandy1000Sl2;
}
// The two built on an 80286, in what is otherwise a Tandy 1000 and not an AT.
[[nodiscard]] constexpr bool is_tandy_286(Model model) {
  return model == Model::kTandy1000Tx || model == Model::kTandy1000Tl;
}
// Those with a ROM in pages, a converter for sound and 640 dots of sixteen colours.
[[nodiscard]] constexpr bool is_later_tandy(Model model) {
  return model == Model::kTandy1000Tl || model == Model::kTandy1000Sl2;
}

[[nodiscard]] constexpr bool is_amstrad(Model model) { return model == Model::kPc1512 || model == Model::kPc1640; }
// Those with an 8086 and memory of 16 bits, but slots of 8.
[[nodiscard]] constexpr bool is_fast_8086(Model model) { return is_amstrad(model) || model == Model::kM24; }

// The Soviet ones: an 8086 with memory of 16 bits at the PC's own speed, and slots of 8.
[[nodiscard]] constexpr bool is_soviet(Model model) { return model >= Model::kEs1840 && model <= Model::kIskra1031; }
// Of those, the Minsk machines, whose display adapters have their characters in memory.
[[nodiscard]] constexpr bool is_es(Model model) { return model >= Model::kEs1840 && model <= Model::kEs1845; }
// Built on an 8086 with slots of 8 bits.
[[nodiscard]] constexpr bool has_narrow_slots(Model model) { return is_fast_8086(model) || is_soviet(model); }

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
  std::vector<std::uint8_t> paged;       // a ROM that the machine has a page of at a time
  std::vector<std::uint8_t> controllers; // the M24's keyboard controller's program, and its keyboard's
  std::vector<std::uint8_t> characters;  // the character generator of the display adapter or the board
};

[[nodiscard]] std::span<const emu::FirmwareRequirement> firmware_files();
// Throws std::runtime_error naming the file that is missing.
[[nodiscard]] RomSet load_roms(Model model, const emu::CoreCreateParams& params);

} // namespace vitrine::cores::ibmpc

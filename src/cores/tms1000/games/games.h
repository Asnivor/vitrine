// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/handheld.h"
#include "devices/cpu/tms1000/tms1000_instructions.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::tms1000 {

inline constexpr int kPeriods = 6; // of the oscillator, for an instruction

[[nodiscard]] constexpr int binary_speaker(std::uint32_t level) {
  return level != 0 ? handhelds::Game::kSpeakerFull : 0;
}

// One of the files that make the chip a game's.
struct File {
  const char* label = "";
  std::size_t size = 0; // 0: the game has none
  const char* sha1 = "";
};

struct TiGame {
  handhelds::Game game;
  devices::Tms1000Model chip = devices::Tms1000Model::Tms1000;
  File program;
  File second_program; // another revision, which is as good
  File output_array;
  File instruction_array; // the calculators' chips only
  File micro_array;
  File segment_array;
  // What the chip's outputs do.
  handhelds::Game::Outputs (*wire)(std::uint32_t r, std::uint32_t o) = nullptr;
};

[[nodiscard]] const TiGame& simon();
[[nodiscard]] const TiGame& super_simon();
[[nodiscard]] const TiGame& merlin();
[[nodiscard]] const TiGame& master_merlin();
[[nodiscard]] const TiGame& copy_cat();
[[nodiscard]] const TiGame& comp_iv();
[[nodiscard]] const TiGame& amaze_a_tron();
[[nodiscard]] const TiGame& electronic_quarterback();
[[nodiscard]] const TiGame& head_to_head_football();
[[nodiscard]] const TiGame& bank_shot();
[[nodiscard]] const TiGame& split_second();

} // namespace vitrine::cores::tms1000

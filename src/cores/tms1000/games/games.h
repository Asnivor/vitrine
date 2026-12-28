// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/handheld.h"
#include "devices/cpu/tms1000/tms1000_instructions.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::tms1000 {

inline constexpr int kPeriods = 6; // of the oscillator, for an instruction

[[nodiscard]] constexpr int binary_speaker(std::uint32_t level) {
  return level != 0 ? handhelds::Game::kSpeakerFull : 0;
}

// A loudspeaker between two outputs.
[[nodiscard]] constexpr int two_pin_speaker(bool one, bool other) {
  return (static_cast<int>(one) - static_cast<int>(other)) * handhelds::Game::kSpeakerFull;
}

// One of the files that make the chip a game's.
struct File {
  const char* label = "";
  std::size_t size = 0; // 0: the game has none
  const char* sha1 = "";
};

// Parts beside the chip that remember something.
enum class Extra {
  None,
  Capacitor, // charged by R9, which K8 watches: the time it takes to run down is a game's random number
  Shifter,   // a DS8874 that walks along the display's grids: R1 starts it, R0 moves it on. A game sees it above R15
  Beeper,    // an oscillator for the loudspeaker, which R15 turns on
  Flippers,  // buttons that light a lamp of their own beside what they tell the chip
  Sleep,     // the pin HALT: the chip stands still while O5 and K4 are both low
  Drum,      // a motor on R9 turns three times eight cards behind windows; K8 sees the holes in its disc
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
  // The output array's words, for a chip whose array nobody has read yet.
  std::span<const std::uint16_t> known_outputs{};
  Extra extra = Extra::None;
  std::uint32_t tied_output = 0; // an R output that is also joined to one of the inputs
  std::uint8_t tied_input = 0;
  std::uint16_t off_line = 0; // the output that switches the game off when it goes low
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
// Those of the files *_tables.cpp, in the order in which they are offered.
[[nodiscard]] std::vector<const TiGame*> coleco_games();
[[nodiscard]] std::vector<const TiGame*> entex_games();
[[nodiscard]] std::vector<const TiGame*> board_games();
[[nodiscard]] std::vector<const TiGame*> learning_games();
[[nodiscard]] std::vector<const TiGame*> team_games();
[[nodiscard]] std::vector<const TiGame*> pastime_games();
[[nodiscard]] std::vector<const TiGame*> lighted_games();

} // namespace vitrine::cores::tms1000

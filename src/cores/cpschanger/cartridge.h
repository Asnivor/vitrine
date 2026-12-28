// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) Paul Leaman
// Derived from: MAME @ db241df3f0 src/mame/capcom/cps1.cpp, src/mame/capcom/cps1_v.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/cpschanger/kabuki.h"
#include "devices/video/cps1/cps1_video.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::cpschanger {

// The numbers of these three are in files: new ones go at the end.
enum class Game : std::uint8_t {
  WarriorsOfFateHome, // the two that were made for the CPS Changer
  StreetFighterAlpha,
  WarriorsOfFate, // and the arcade's boards in its case
  FinalFight,
  KingOfDragons,
  CaptainCommando,
  KnightsOfTheRound,
  StreetFighter2,
  CapcomWorld2,
  SlamMasters,
  Count,
};
// The CPS-B, and for the last kind, the 21, what its battery made of it.
enum class Chip : std::uint8_t {
  B01,
  B02,
  B03,
  B04,
  B05,
  B21,
  B21Battery2,
  B21Battery3,
  B21Battery4,
  B21Battery6,
  B21Sound1,
  B21Sound4,
  B21Sound5,
  Count,
};
// The one that shares the graphics out.
enum class Pal : std::uint8_t {
  S224b,
  S222b,
  Kd29b,
  Kd22b,
  Cc63b,
  Kr63b,
  Kr22b,
  S9263b,
  Q522b,
  Tk263b,
  Mb63b,
  Sfz63b,
  Count,
};

// How the buttons are wired.
enum class Controls : std::uint8_t {
  Home,
  Arcade,      // three buttons, up to four players
  SixButtons,  // the kicks on a port of their own
  SlamMasters, // the third button of players 3 and 4 is on the first two's port
  Quiz,        // four buttons and no stick
};

struct GameFacts {
  Controls controls;
  bool fast;   // a 68000 of 12 MHz, not 10
  bool qsound; // the sound of the later boards, with an EEPROM in place of switches
  const KabukiKey* key;
  std::array<std::uint8_t, 3> switches; // all off is FFh
  bool has_free_play;                   // switch C3
};

[[nodiscard]] const GameFacts& facts_of(Game game);
[[nodiscard]] const devices::Cps1Video::Registers& registers_of(Chip chip);
[[nodiscard]] const devices::Cps1Video::Map& map_of(Pal pal);

// A ".cps" file, Vitrine's own: 64 bytes that say what is on the board and how large its four memories are, and then
// those as the board sees them.
//
//    0  "VCPS", 1
//    5  the game, the CPS-B and the PAL, as they are numbered above
//    8  where the CPS-B has the ports of players 3 and 4; nought for none
//   16  the sizes of the 68000's program, the Z80's, the samples and the graphics, four bytes each, the lowest first
struct CpsFile {
  static constexpr std::size_t kHeadSize = 64;
  static constexpr std::array<std::uint8_t, 5> kMagic = {'V', 'C', 'P', 'S', 1};

  Game game{};
  Chip chip{};
  Pal pal{};
  std::uint8_t player3 = 0;
  std::uint8_t player4 = 0;
  std::span<const std::uint8_t> program; // with the upper byte of a word first
  std::span<const std::uint8_t> sound_program;
  std::span<const std::uint8_t> samples;
  std::span<const std::uint8_t> graphics;

  // Throws std::runtime_error for what isn't one.
  static CpsFile parse(std::span<const std::uint8_t> image);
};

} // namespace vitrine::cores::cpschanger

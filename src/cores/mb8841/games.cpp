// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/mb8841/games.h"

#include "cores/handhelds/scrabble_lexor.h"

#include <array>
#include <span>

namespace vitrine::cores::mb8841 {

using handhelds::Game;

std::span<const Game* const> games() {
  static const Game kLexor = [] {
    Game game = handhelds::scrabble_lexor("scrablex", "Scrabble Lexor");
    game.clock_hz = 500'000;
    game.cycles = 6;
    return game;
  }();
  static constexpr std::array<const Game*, 1> kGames = {&kLexor};
  return kGames;
}

} // namespace vitrine::cores::mb8841

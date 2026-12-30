// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/cop400/games.h"

namespace vitrine::cores::cop400 {

std::span<const CopGame* const> games() {
  static const std::vector<const CopGame*> kGames = [] {
    std::vector<const CopGame*> all = sport_games();
    for (const auto& more : {toy_games(), desk_games(), later_games()}) {
      all.insert(all.end(), more.begin(), more.end());
    }
    return all;
  }();
  return kGames;
}

} // namespace vitrine::cores::cop400

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pic165x/games.h"

namespace vitrine::cores::pic165x {

std::span<const PicGame* const> games() {
  static const std::vector<const PicGame*> kGames = [] {
    std::vector<const PicGame*> all = toy_games();
    const auto more = sport_games();
    all.insert(all.end(), more.begin(), more.end());
    return all;
  }();
  return kGames;
}

} // namespace vitrine::cores::pic165x

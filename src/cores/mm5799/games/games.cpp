// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/mm5799/games.h"

namespace vitrine::cores::mm5799 {

std::span<const MmGame* const> games() {
  static const std::vector<const MmGame*> kGames = [] {
    std::vector<const MmGame*> all = sport_games();
    const auto more = desk_games();
    all.insert(all.end(), more.begin(), more.end());
    return all;
  }();
  return kGames;
}

} // namespace vitrine::cores::mm5799

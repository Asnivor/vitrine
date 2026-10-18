// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The names a medium is looked up by in libretro's thumbnail sets.

#include "host/artwork/artwork_service.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::host::libretro_names;

TEST_CASE("Artwork: libretro names from TOSEC names", "[artwork]") {
  using V = std::vector<std::string>;
  CHECK(libretro_names("Manic Miner (1992)(Revelation Software).dsk") ==
        V{"Manic Miner (1992)(Revelation Software)", "Manic Miner"});
  // flags, side numbering and Vitrine's own side suffix go
  CHECK(libretro_names("Gryzor (1987)(Ocean)(Side A)[a].dsk")[0] == "Gryzor (1987)(Ocean)");
  CHECK(libretro_names("Gryzor (1987)(Ocean).dsk (side B)")[0] == "Gryzor (1987)(Ocean)");
  CHECK(libretro_names("Batman (1986)(Ocean)(Disk 1 of 2).dsk")[0] == "Batman (1986)(Ocean)");
  // characters no file name holds
  CHECK(libretro_names("Robocop: Part 2 (1990)(Ocean).cdt")[0] == "Robocop_ Part 2 (1990)(Ocean)");
  // a language kept as a later choice
  const auto fr = libretro_names("Aigle d'Or, L' - Le Retour (1992)(Loriciels)(fr)(Disk 1 of 2)[cr Genesis].dsk");
  CHECK(fr[0] == "Aigle d'Or, L' - Le Retour (1992)(Loriciels)");
  CHECK(fr[1] == "Aigle d'Or, L' - Le Retour (1992)(Loriciels)(fr)");
  // a plain name
  CHECK(libretro_names("Burnin' Rubber.cpr") == V{"Burnin' Rubber"});
}

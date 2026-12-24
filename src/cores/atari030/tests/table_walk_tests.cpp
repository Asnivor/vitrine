// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atari030/table_walk.h"

#include <catch2/catch_test_macros.hpp>

namespace vitrine::cores::atari030 {

TEST_CASE("68030 table walk: its cycles are told from the program's", "[atari030]") {
  TableWalk walk;
  // the program's own read of the protected memory: its port is asked for first
  walk.program_cycle(0x700);
  CHECK_FALSE(walk.reads<4>(0x700));
  CHECK_FALSE(walk.reads<2>(0x700));
  CHECK_FALSE(walk.writes<2>(0x702));
  // the MMU's: a descriptor is read, and marked as used
  CHECK(walk.reads<4>(0x740));
  CHECK(walk.writes<2>(0x742));
  CHECK_FALSE(walk.writes<4>(0x742));
  CHECK_FALSE(walk.writes<2>(0x748));
  // one of two longwords is marked in its first
  CHECK(walk.reads<4>(0x750));
  CHECK(walk.reads<4>(0x754));
  CHECK(walk.writes<2>(0x752));
  // on a sixteen-bit bus the table is named
  walk.table_cycle(0x760);
  CHECK(walk.writes<2>(0x762));
  // and the program's next cycle ends it
  walk.program_cycle(0x742);
  CHECK_FALSE(walk.writes<2>(0x742));
}

} // namespace vitrine::cores::atari030

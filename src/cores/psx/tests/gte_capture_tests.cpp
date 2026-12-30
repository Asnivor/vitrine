// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "cores/shared/tests/test_machine.h"
#include "devices/cpu/psx_gte/psx_gte.h"

#include <charconv>
#include <fstream>
#include <string>
#include <string_view>

namespace {

unsigned field(std::string_view line, std::string_view prefix, int base = 10) {
  const auto position = line.find(prefix);
  REQUIRE(position != std::string_view::npos);
  unsigned value = 0;
  const auto parsed = std::from_chars(line.data() + position + prefix.size(), line.data() + line.size(), value, base);
  REQUIRE(parsed.ec == std::errc{});
  return value;
}

TEST_CASE("PlayStation GTE register capture (local)", "[psx][gte][local]") {
  const auto path = vitrine::cores::testing::kLocalData / "consoles/psx-tests/gte-fuzz/gte_valid_0xc0ffee_50.log";
  std::ifstream capture(path);
  if (!capture) {
    SKIP("Missing " << path.string());
  }

  vitrine::devices::PsxGte gte;
  std::string line;
  unsigned test = 0, commands = 0, reads = 0, writes = 0;
  std::array<unsigned, 64> seen{};
  while (std::getline(capture, line)) {
    if (line.starts_with("Test ")) {
      test = field(line, "Test ");
      gte = {};
    } else if (line.starts_with("> r[")) {
      const unsigned index = field(line, "r[");
      REQUIRE(index == writes % 64);
      gte.write(index, field(line, "0x", 16));
      ++writes;
    } else if (line.starts_with("GTE ")) {
      const unsigned op = field(line, "0x", 16);
      REQUIRE(op < seen.size());
      ++seen[op];
      const unsigned selectors = (field(line, "mx=") << 17) | (field(line, "vx=") << 15) | (field(line, "tx=") << 13);
      gte.command(op | selectors | (field(line, "sf=") << 19) | (field(line, "lm=") << 10));
      ++commands;
    } else if (line.starts_with("< r[")) {
      const unsigned index = field(line, "r[");
      REQUIRE(index == reads % 64);
      const auto expected = field(line, "0x", 16);
      CAPTURE(test, index);
      REQUIRE(gte.read(index) == expected);
      ++reads;
    }
  }
  // The final 50 cases exercise just the register interface (section 40h).
  CHECK(test == 1150);
  CHECK(commands == 1100);
  CHECK(writes == 1150 * 64);
  CHECK(reads == writes);
  for (unsigned count : seen) {
    if (count != 0) {
      CHECK(count == 50);
    }
  }
}

} // namespace

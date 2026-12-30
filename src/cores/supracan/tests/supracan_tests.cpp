// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Super A'Can with its own ROMs and cartridges (local). Our own ROMs for it are in tests/roms/supracan.

#include "cores/shared/tests/test_machine.h"
#include "cores/supracan/lockout.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;
using cores::acan::Lockout;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kGames = cores::testing::kLocalData / "consoles/supracan";

std::uint8_t lockout_read(Lockout& chip, std::uint8_t address) {
  chip.write(true, address);
  return chip.read(false);
}

void insert_game(TestMachine& machine, const std::string& set) {
  std::error_code none;
  std::vector<std::filesystem::path> chips;
  for (const auto& entry : std::filesystem::directory_iterator(kGames / set, none)) {
    chips.push_back(entry.path());
  }
  if (chips.empty()) {
    SKIP("Local software is missing: " << set);
  }
  // The program's chip has the extension .0, the data's .1.
  std::ranges::sort(chips, {}, [](const std::filesystem::path& path) { return path.extension(); });
  std::vector<std::uint8_t> image;
  for (const auto& chip : chips) {
    const auto bytes = cores::testing::read_file(chip);
    image.insert(image.end(), bytes.begin(), bytes.end());
  }
  machine.insert("cartridge", image, set + ".bin");
}

} // namespace

TEST_CASE("Super A'Can: the cartridge's lockout chip", "[supracan]") {
  Lockout chip;
  chip.power_on();
  CHECK(chip.read(true) == 0x7F);
  CHECK(lockout_read(chip, 0x20) == 'U');
  CHECK(lockout_read(chip, 0x21) == 'M');
  chip.write(false, 0x12); // its ROM stays
  CHECK(lockout_read(chip, 0x21) == 'M');
  chip.write(true, 0xC5); // seven bits
  chip.write(false, 0x34);
  CHECK(chip.read(true) == 0x45);
  CHECK(lockout_read(chip, 0x45) == 0x34);
  CHECK(lockout_read(chip, 0x60) == 0);
  // The sums that the console's ROM wants of the made-up key
  unsigned sum = 0;
  for (std::uint8_t at = 0x20; at < 0x2C; ++at) {
    sum += lockout_read(chip, at);
  }
  CHECK(lockout_read(chip, 0x2C) == (sum & 0xFF));
  CHECK((lockout_read(chip, 0x2D) + sum) % 256 == 0);
  CHECK((lockout_read(chip, 0x2E) + lockout_read(chip, 0x2F)) % 256 == 0);
}

TEST_CASE("Super A'Can: the same after going back to a state", "[supracan][determinism]") {
  TestMachine machine("supracan", "");
  insert_game(machine, "sonevil");
  cores::testing::check_replay(machine, 900, [](int frame) {
    return frame % 60 < 6 ? std::vector<std::string>{"P1 Start"} : std::vector<std::string>{};
  });
}

TEST_CASE("Super A'Can: cartridges start", "[supracan]") {
  for (const std::string set : {"boomzoo", "formduel", "gamblord", "jttlaugh", "magipool", "monopoly", "sangofgt",
                                "slghtsag", "sonevil", "speedyd", "staiwbbl"}) {
    DYNAMIC_SECTION(set) {
      TestMachine machine("supracan", "");
      insert_game(machine, set);
      const auto dark = machine.picture();
      CHECK(machine.run_until([&] { return machine.rows_changed(dark) > 60; }, 1500));
    }
  }
}

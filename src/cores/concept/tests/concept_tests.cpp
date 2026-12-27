// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Corvus Concept with its own boot ROM and Corvus's CCOS disks: the ROM's start with no disk, the system started
// from its 8-inch floppy, a key that it answers, and a run that replays from a state.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::check_controls;
using cores::testing::check_replay;
using cores::testing::kLocalData;
using cores::testing::TestMachine;

const std::filesystem::path kDisks = kLocalData / "m68kbox/concept-disks";

} // namespace

TEST_CASE("Corvus Concept: the boot ROM draws its screen (local)", "[concept][local]") {
  TestMachine machine("concept", "concept", {{"boot", std::string("prompt")}});
  check_controls(machine);
  machine.run(600); // it tests its memory for six seconds first
  CHECK(machine.lit_pixels() > 1000); // its heading, its verdict and the question which device to start from
}

TEST_CASE("Corvus Concept: CCOS starts from its floppy and the picture goes on changing (local)", "[concept][local]") {
  TestMachine machine("concept", "concept");
  machine.insert_file("disk1", kDisks / "FBOOT.img");
  machine.run(600);
  const int after_rom = machine.lit_pixels();
  CHECK(after_rom > 1000);
  // the system loads for a long time and then draws its windows: the picture is another one by then
  auto picture = machine.picture();
  int changes = 0;
  for (int second = 0; second < 40; ++second) {
    machine.run(60);
    auto now = machine.picture();
    changes += now != picture ? 1 : 0;
    picture = std::move(now);
  }
  CHECK(changes > 3);
  CHECK(machine.lit_pixels() != after_rom);
}

TEST_CASE("Corvus Concept: a run is deterministic and a state halfway replays it (local)", "[concept][local]") {
  TestMachine machine("concept", "concept");
  machine.insert_file("disk1", kDisks / "FBOOT.img");
  // the disk is being read at the half, and a key goes down after it
  check_replay(machine, 600, [](int frame) {
    return frame >= 400 && frame < 404 ? std::vector<std::string>{"Key F"} : std::vector<std::string>{};
  });
}

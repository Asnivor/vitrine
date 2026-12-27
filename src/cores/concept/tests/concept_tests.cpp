// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Corvus Concept with its own boot ROM and Corvus's CCOS disks: the ROM's start with no disk, the system started
// from its 8-inch floppy to its dispatcher, a function key that it answers, and a run that replays from a state.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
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

TEST_CASE("Corvus Concept: CCOS starts from its floppy, and its dispatcher takes a function key (local)",
          "[concept][local]") {
  TestMachine machine("concept", "concept");
  machine.insert_file("disk1", kDisks / "FBOOT.img");
  machine.run(600);
  const int after_rom = machine.lit_pixels();
  CHECK(after_rom > 1000); // the ROM's lines, down to "FLOPPY DISK BOOT"
  // The system loads for nearly two minutes, then draws its windows' frames and the ten function keys' labels, five of
  // them lit boxes with a name in (SetVol, ListVol, ClrWndow, SelWndow, Restart).
  constexpr int kDesktopDots = 5000;
  REQUIRE(machine.run_until([&] { return machine.lit_pixels() > kDesktopDots; }, 9000));
  machine.run(120);
  const auto desktop = machine.picture();
  const int with_labels = machine.lit_pixels();
  // F5 is ListVol: the dispatcher asks "List which volume directory?" and the labels go while it waits for the name
  machine.press({"Key F5"}, 4, 300);
  CHECK(machine.picture() != desktop);
  CHECK(machine.lit_pixels() < with_labels - 2000);
}

TEST_CASE("Corvus Concept: a run is deterministic and a state halfway replays it (local)", "[concept][local]") {
  TestMachine machine("concept", "concept");
  machine.insert_file("disk1", kDisks / "FBOOT.img");
  // the disk is being read at the half, and a key goes down after it
  check_replay(machine, 600, [](int frame) {
    return frame >= 400 && frame < 404 ? std::vector<std::string>{"Key F"} : std::vector<std::string>{};
  });
}

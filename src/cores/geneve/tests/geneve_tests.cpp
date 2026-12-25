// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Geneve 9640 and the GenMod with their own ROMs and GeneveOS: each disk card, the prompt, the mouse, the TI-99/4A
// mode with its speech, writing to a disk, and savestates. Its chips have their own tests.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kDisks = cores::testing::kLocalData / "geneve/whtech";
const std::filesystem::path kSystem = kDisks / "GeneveOpSys650-redistributionpermitted2020.dsk";
constexpr int kSectorBytes = 256;

// The system's text screen has its characters from the start of the video memory, 80 to a line.
bool shows(TestMachine& machine, std::string_view text) {
  auto* memory = machine.session().core().service<emu::MemoryDomains>()->find("Video RAM");
  REQUIRE(memory != nullptr);
  std::string all;
  for (std::uint64_t at = 0; at < memory->size(); ++at) {
    all += static_cast<char>(memory->peek(at));
  }
  return all.find(text) != std::string::npos;
}

void start(TestMachine& machine, const std::filesystem::path& disk) {
  machine.insert_file("dsk1", disk);
  REQUIRE(machine.run_until([&] { return shows(machine, "A:\\>"); }, 4200));
}

int differences(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
  int count = 0;
  for (std::size_t at = 0; at < std::min(a.size(), b.size()); at += kSectorBytes) {
    count += std::equal(a.begin() + static_cast<std::ptrdiff_t>(at),
                        a.begin() + static_cast<std::ptrdiff_t>(at) + kSectorBytes,
                        b.begin() + static_cast<std::ptrdiff_t>(at))
                 ? 0
                 : 1;
  }
  return count;
}

} // namespace

TEST_CASE("Geneve: GeneveOS starts, tells the time and lists its disk (local)", "[geneve][local]") {
  struct Case {
    const char* model;
    TestMachine::Sync sync;
  };
  const std::vector<Case> cases = {
      {"geneve", {}},
      {"geneve", {{"boot_rom", std::string("0.98")}, {"disk_card", std::string("CorComp")}}},
      {"genmod", {{"keyboard", std::string("83")}}},
  };
  for (std::size_t index = 0; index < cases.size(); ++index) {
    DYNAMIC_SECTION("machine " << index) {
      TestMachine machine("geneve", cases[index].model, cases[index].sync);
      start(machine, kSystem);
      CHECK(shows(machine, "GENEVE OS Version 6.50"));
      CHECK(shows(machine, "Wednesday 06-01-88"));
      machine.type("DIR");
      machine.press({"Key /"});
      machine.type("W\n");
      CHECK(machine.run_until([&] { return shows(machine, "138 sectors free"); }, 900));
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("Geneve: a single-density disk starts through TI's card (local)", "[geneve][local]") {
  TestMachine machine("geneve", "geneve", {{"disk_card", std::string("TI")}});
  start(machine, kDisks / "x/made/ticard.dsk");
  CHECK(shows(machine, "GENEVE OS Version 6.50"));
}

TEST_CASE("Geneve: boot ROM 2.00 looks for SYSTEM-SYS (local)", "[geneve][local]") {
  TestMachine machine("geneve", "geneve", {{"boot_rom", std::string("2.00")}});
  start(machine, kDisks / "x/made/rom200.dsk");
  CHECK(shows(machine, "GENEVE OS Version 6.50"));
}

TEST_CASE("Geneve: a file is copied to another disk (local)", "[geneve][local]") {
  TestMachine machine("geneve", "geneve");
  const auto target = kDisks / "x/made/games1.dsk";
  machine.insert_file("dsk2", target);
  start(machine, kDisks / "x/made/basic.dsk");
  machine.type("COPY BASIF B");
  machine.press_shifted("Key Left Shift", "Key ;");
  machine.type("ABC\n");
  REQUIRE(machine.run_until([&] { return shows(machine, "File(s) copied"); }, 2400));
  machine.run(120);
  const auto written = machine.session().core().service<emu::MediaBay>()->written(machine.slot("dsk2"), 0);
  REQUIRE(written.has_value());
  const auto before = cores::testing::read_file(target);
  REQUIRE(written->image.size() == before.size());
  constexpr int kFileSectors = 35;
  constexpr int kIndexSectors = 3; // the volume, the directory and the file's own
  CHECK(differences(before, written->image) == kFileSectors + kIndexSectors);
}

TEST_CASE("Geneve: MyArt takes the mouse (local)", "[geneve][local]") {
  TestMachine machine("geneve", "geneve");
  start(machine, kDisks / "x/made/myart.dsk");
  machine.type("MYART\n");
  machine.run(1300);
  const auto before = machine.picture();
  auto input = machine.session().make_input();
  const auto across = machine.session().controller().find_axis("P1 Mouse X");
  REQUIRE(across.has_value());
  input.set_axis(*across, 4);
  for (int frame = 0; frame < 30; ++frame) {
    machine.session().run_frame(input);
  }
  machine.run(10);
  CHECK(machine.picture() != before);
  // The right button takes the colours away: a band at the bottom.
  const auto moved = machine.picture();
  machine.press({"P1 Mouse Right"}, 8, 60);
  CHECK(machine.rows_changed(moved) > 30);
}

TEST_CASE("Geneve: Parsec runs in the TI-99/4A mode, and speaks (local)", "[geneve][local]") {
  const auto loudness = [](bool speech) {
    TestMachine machine("geneve", "geneve", {{"speech", speech}});
    start(machine, kDisks / "x/made/games1.dsk");
    machine.run(150); // its AUTOEXEC
    machine.type("GPL PARSEC\n");
    REQUIRE(machine.run_until([&] { return shows(machine, "FOR PARSEC"); }, 2400));
    machine.press({"Key 3"}, 8, 300);
    machine.press({"Key 1"}, 8, 0);
    double sum = 0;
    for (int frame = 0; frame < 240; ++frame) {
      machine.run(1);
      const auto samples = machine.session().core().audio().samples;
      for (const auto sample : samples) {
        sum += static_cast<double>(sample) * sample;
      }
    }
    return sum;
  };
  const double silent = loudness(false);
  CHECK(silent > 0);
  CHECK(loudness(true) > 4 * silent);
}

TEST_CASE("Geneve: a run replays from a savestate (local)", "[geneve][local]") {
  TestMachine machine("geneve", "geneve");
  machine.insert_file("dsk1", kSystem);
  cores::testing::check_replay(machine, 2900, [](int frame) -> std::vector<std::string> {
    constexpr int kTyping = 2600;
    const std::vector<std::string> keys = {"Key D", "Key I", "Key R", "Key Enter"};
    const int step = (frame - kTyping) / 8;
    if (frame >= kTyping && step < static_cast<int>(keys.size()) && (frame - kTyping) % 8 < 4) {
      return {keys[static_cast<std::size_t>(step)]};
    }
    return {};
  });
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Pippin with its own discs (local). Our own ROM for it is in tests/roms/pippin.

#include "cores/shared/tests/test_machine.h"
#include "emu/services.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kDiscs = cores::testing::kLocalData / "consoles/pippin/discs";
constexpr int kStartScreen = 900; // the console's own, asking for a disc
constexpr int kNavigatorMenu = 3400;

void turn_ball(TestMachine& machine, int x, int y, int frames) {
  auto& session = machine.session();
  auto input = session.make_input();
  input.set_axis(*session.controller().find_axis("P1 Ball X"), x);
  input.set_axis(*session.controller().find_axis("P1 Ball Y"), y);
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input);
  }
}

int loudest(TestMachine& machine, int frames) {
  int peak = 0;
  for (int frame = 0; frame < frames; ++frame) {
    machine.run(1);
    for (const auto sample : machine.session().core().audio().samples) {
      peak = std::max(peak, std::abs(static_cast<int>(sample)));
    }
  }
  return peak;
}

} // namespace

TEST_CASE("Pippin: every ROM asks for a disc", "[pippin]") {
  for (const std::string rom : {"1.3", "1.2", "1.0", "gm"}) {
    DYNAMIC_SECTION(rom) {
      TestMachine machine("pippin", "", {{"rom", rom}});
      machine.run(kStartScreen);
      CHECK(machine.lit_pixels() > 10'000);
    }
  }
}

TEST_CASE("Pippin: a television's picture", "[pippin]") {
  for (const std::string video : {"ntsc", "pal"}) {
    DYNAMIC_SECTION(video) {
      TestMachine machine("pippin", "", {{"video", video}});
      machine.run(kStartScreen);
      const auto rate = machine.session().core().refresh_rate();
      const double hertz = static_cast<double>(rate.num) / static_cast<double>(rate.den);
      INFO(hertz);
      CHECK((video == "pal" ? hertz > 49 && hertz < 51 : hertz > 59 && hertz < 61));
      CHECK(machine.lit_pixels() > 10'000);
    }
  }
}

TEST_CASE("Pippin: the pad's ball and buttons in the Navigator's menu", "[pippin]") {
  TestMachine machine("pippin", "");
  machine.insert_file("cdrom", kDiscs / "Pippin Navigator CD Ver. 1.1 (Japan) (Rev A).cue");
  machine.run(kNavigatorMenu);
  const auto before = machine.picture();
  turn_ball(machine, 6, 6, 20);
  machine.run(10);
  CHECK(machine.rows_changed(before) > 10); // the arrow is elsewhere
  const auto menu = machine.picture();
  machine.press({"P1 Left Shoulder"}, 10, 200); // the shoulder buttons are a mouse's
  CHECK(machine.rows_changed(menu) > 100);
}

TEST_CASE("Pippin: its discs start", "[pippin]") {
  struct Disc {
    const char* name;
    int frames;
    int lit;
  };
  static constexpr Disc kList[] = {
      {"Gundam Tactics - Mobility Fleet0079 (Japan) (Rev A)", 3600, 80'000},
      {"Shichi Sokusen (Japan) (Rev A)", 3400, 4'000},
      {"TV Works Ver. POP (Japan) (En,Ja) (Rev A)", 3400, 20'000},
      {"Tunin' Glue (Japan) (Rev A)", 1800, 20'000},
  };
  for (const Disc& disc : kList) {
    DYNAMIC_SECTION(disc.name) {
      TestMachine machine("pippin", "");
      machine.insert_file("cdrom", kDiscs / (std::string(disc.name) + ".cue"));
      machine.run(disc.frames);
      CHECK(machine.lit_pixels() > disc.lit);
    }
  }
}

TEST_CASE("Pippin: Thomas's film with its sound", "[pippin]") {
  TestMachine machine("pippin", "");
  machine.insert_file("cdrom", kDiscs / "Hashitte Asobou! Kikansha Thomas (Japan) (Rev A).cue");
  machine.run(3000);
  CHECK(loudest(machine, 300) > 5'000);
  CHECK(machine.lit_pixels() > 200'000);
}

TEST_CASE("Pippin: the same after going back to a state", "[pippin][determinism]") {
  TestMachine machine("pippin", "", {{"second_pad", true}});
  machine.insert_file("cdrom", kDiscs / "Tunin' Glue (Japan) (Rev A).cue");
  cores::testing::check_replay(machine, 1600, [](int frame) {
    return frame % 40 < 6 ? std::vector<std::string>{"P1 Left Shoulder", "P2 Red"} : std::vector<std::string>{};
  });
}

TEST_CASE("Pippin: a trace doesn't change what happens", "[pippin]") {
  TestMachine plain("pippin", "");
  TestMachine traced("pippin", "");
  std::size_t lines = 0;
  traced.session().core().service<emu::Tracer>()->set_trace_sink([&lines](const emu::TraceLine&) { ++lines; });
  constexpr int kFrames = 30; // the processor is let go in the eighteenth
  plain.run(kFrames);
  traced.run(kFrames);
  CHECK(lines > 100'000);
  CHECK((plain.session().save_state() == traced.session().save_state()));
}

TEST_CASE("Pippin: the recompiler does what the interpreter does", "[pippin][recompiler]") {
  TestMachine quick("pippin", "");
  TestMachine right("pippin", "");
  emu::SettingsValues settings(right.session().factory().settings_schema());
  settings.set("recompiler", false);
  right.session().core().put_settings(settings);
  for (TestMachine* machine : {&quick, &right}) {
    machine->insert_file("cdrom", kDiscs / "Tunin' Glue (Japan) (Rev A).cue");
  }
  constexpr int kFrames = 1900, kStep = 50;
  for (int frame = 0; frame < kFrames; frame += kStep) {
    INFO("frame " << frame);
    quick.run(kStep);
    right.run(kStep);
    REQUIRE((quick.session().save_state() == right.session().save_state()));
  }
}

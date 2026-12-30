// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The PC-FX with its BIOS and discs (local). Our own ROM for it is in tests/roms/pcfx.

#include "cores/pcfx/ports.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;
using cores::pcfx::InterruptControl;
using cores::pcfx::PadPort;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kDiscs = cores::testing::kLocalData / "consoles/pcfx";
const std::filesystem::path kOurDisc = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/pcfx/disc.bundle";

} // namespace

TEST_CASE("PC-FX: who interrupts, and with which level", "[pcfx]") {
  InterruptControl control;
  control.write(2, 1 << 3 | 3 << 6 | 4 << 9);
  control.write(3, 2 | 5 << 6);
  CHECK(control.level(InterruptControl::kTimer) == -1); // nobody is let through yet
  control.write(1, 0);
  CHECK(control.level(0) == -1);
  CHECK(control.level(InterruptControl::kTimer) == 13);
  CHECK(control.level(InterruptControl::kKing | InterruptControl::kPads) == 11);
  control.write(2, 0); // the levels stay while somebody is
  CHECK(control.read(2, 0) == (1 << 3 | 3 << 6 | 4 << 9));
  control.write(1, InterruptControl::kKing);
  CHECK(control.level(InterruptControl::kKing | InterruptControl::kPads) == 10);
  CHECK(control.read(0, 0x14) == 0x14);
}

TEST_CASE("PC-FX: the timer counts in steps of 15 clocks", "[pcfx]") {
  cores::pcfx::Timer timer;
  timer.reset();
  timer.write_period(100);
  timer.write_control(3, 1000);
  CHECK(timer.counter(1000) == 100);
  CHECK(timer.counter(1000 + 15 * 40) == 60);
  CHECK(timer.next_event() == 1000 + 1500);
  timer.run_to(2499);
  CHECK_FALSE(timer.interrupt());
  timer.run_to(2500);
  CHECK(timer.interrupt());
  timer.write_control(3, 2600); // seen to, and it runs on
  CHECK_FALSE(timer.interrupt());
  CHECK(timer.next_event() == 4000);
}

TEST_CASE("PC-FX: a pad sends when it is asked", "[pcfx]") {
  PadPort port;
  port.reset();
  CHECK_FALSE(port.write_control(4, 0));
  CHECK(port.write_control(5, 0));
  CHECK((port.status() & 9) == 1);
  port.finish(0xF0001234);
  CHECK((port.status() & 9) == 8);
  CHECK(port.interrupt());
  CHECK(port.data(false) == 0x1234);
  CHECK(port.data(true) == 0xF000);
  port.taken();
  CHECK_FALSE(port.interrupt());
}

TEST_CASE("PC-FX: the same after going back to a state", "[pcfx][determinism]") {
  for (const std::string second : {"pad", "mouse"}) {
    DYNAMIC_SECTION(second) {
      TestMachine machine("pcfx", "", {{"port2", second}, {"card", second == "mouse"}});
      machine.insert_file("cdrom", kOurDisc);
      cores::testing::check_replay(machine, 300, [](int frame) {
        return frame % 30 < 6 ? std::vector<std::string>{"P1 Run", "P1 Mode 1", "Mouse Left"}
                              : std::vector<std::string>{};
      });
    }
  }
}

TEST_CASE("PC-FX: the discs start (local)", "[pcfx]") {
  for (const std::string name :
       {"Battle Heat (Japan)", "Choujin Heiki Zeroigar (Japan)", "Sparkling Feather (Japan)"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("pcfx", "");
      machine.insert_file("cdrom", kDiscs / (name + ".chd"));
      int most = 0;
      for (int second = 0; second < 40; ++second) {
        machine.press({"P1 Run"}, 6, 54);
        most = std::max(most, machine.lit_pixels());
      }
      CHECK(most > 10'000);
    }
  }
}

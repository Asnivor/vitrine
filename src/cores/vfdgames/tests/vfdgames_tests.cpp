// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The fluorescent games with their own programs, which are local. Our test ROM (tests/roms/vfdgames) covers the wiring
// without.

#include "cores/shared/tests/test_machine.h"
#include "cores/vfdgames/games.h"
#include "cores/vfdgames/pins.h"
#include "cores/vfdgames/vfd_meter.h"

#include <algorithm>
#include <cstdint>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine::cores;
using namespace vitrine::cores::testing;
using vfdgames::Family;

std::vector<std::uint8_t> figures(TestMachine& machine) {
  auto* display = machine.session().core().service<vitrine::emu::MemoryDomains>()->find("Display");
  REQUIRE(display != nullptr);
  std::vector<std::uint8_t> bytes;
  for (std::uint64_t at = 0; at < display->size(); ++at) {
    bytes.push_back(display->peek(at));
  }
  return bytes;
}

bool audible(TestMachine& machine) {
  const auto audio = machine.session().core().audio().samples;
  return std::ranges::any_of(audio, [](int value) { return value > 300 || value < -300; });
}

} // namespace

TEST_CASE("The fluorescent games' tables name pins that are there", "[vfdgames]") {
  std::set<std::string_view> ids;
  for (const auto games : {vfdgames::hmcs40_games(), vfdgames::ucom4_games(), vfdgames::melps4_games()}) {
    for (const vfdgames::Game& game : games) {
      INFO(game.id);
      CHECK(ids.insert(game.id).second);
      const auto family = game.chip == vfdgames::Chip::M58846                                      ? Family::Mitsubishi
                          : game.chip == vfdgames::Chip::D553 || game.chip == vfdgames::Chip::D552 ? Family::Nec
                                                                                                   : Family::Hitachi;
      const vfdgames::Wiring wiring(game.grids, game.plates, game.strobes, game.speaker, family);
      CHECK(wiring.grid_count() >= 5);
      CHECK(wiring.grid_count() <= 16);
      const auto strobes = vfdgames::read_pins(game.strobes, family);
      for (const vfdgames::Key& key : game.keys) {
        CHECK(vfdgames::pin_mask(key.pins, family) != 0);
        CHECK(key.line < static_cast<int>(strobes.size()));
      }
      for (const vfdgames::Switch& item : game.switches) {
        CHECK(item.positions.size() >= 2);
        for (const vfdgames::Switch::Position& position : item.positions) {
          CHECK_NOTHROW(vfdgames::pin_mask(position.pins, family));
          CHECK(position.line < static_cast<int>(strobes.size()));
        }
      }
    }
  }
  CHECK(ids.size() == 55);
}

TEST_CASE("The fluorescent games: pins by their names", "[vfdgames]") {
  CHECK(vfdgames::read_pins("R00-R11 . D15", Family::Hitachi) == std::vector<int>{0, 1, 2, 3, 4, 5, -1, 47});
  CHECK(vfdgames::read_pins("C3-D0 INT", Family::Nec) == std::vector<int>{11, 12, 48});
  CHECK_THROWS_AS(vfdgames::read_pins("R04", Family::Hitachi), std::runtime_error);
  CHECK_THROWS_AS(vfdgames::read_pins("D16", Family::Hitachi), std::runtime_error);
  CHECK_THROWS_AS(vfdgames::read_pins("K0", Family::Nec), std::runtime_error);
  CHECK(vfdgames::read_pins("S6-F1 K3 D0 T0", Family::Mitsubishi) == std::vector<int>{6, 7, 8, 9, 23, 32, 24});
  CHECK_THROWS_AS(vfdgames::read_pins("R00", Family::Mitsubishi), std::runtime_error);

  vfdgames::Wiring wiring("C0-C1", "E0 . E2", "C1", "I0 ~I1", Family::Nec);
  wiring.put(2, 0x3);
  wiring.put(4, 0x5);
  wiring.put(8, 0x2);
  const auto lines = wiring.lines();
  CHECK(lines.grids == 3);
  CHECK(lines.plates == 5);
  CHECK(lines.strobes == 1);
  CHECK(lines.speaker == -1);
  CHECK(wiring.high(4 * 4 + 2));
  CHECK_FALSE(wiring.high(4 * 4 + 1));
}

TEST_CASE("The fluorescent display: a segment is as bright as the time that it is on", "[vfdgames]") {
  vfdgames::VfdMeter meter(2, 4);
  meter.show(0, 1, 1);   // grid 0, plate 0 for a quarter of the frame
  meter.show(250, 2, 2); // grid 1, plate 1 for an eighth
  meter.show(375, 0, 0);
  meter.end_frame(1000, 1000);
  const auto levels = meter.levels();
  CHECK(levels[0] == 255);
  CHECK(levels[1] == 0);
  CHECK(levels[vfdgames::VfdMeter::kAlways] == 255);
  CHECK(levels[vfdgames::VfdMeter::kPlates + 1] == 127);
  meter.end_frame(2000, 1000); // it stays for a frame, for the programs that need longer than one
  CHECK(meter.levels()[0] == 255);
  meter.end_frame(3000, 1000); // and it fades
  CHECK(meter.levels()[0] > 0);
  CHECK(meter.levels()[0] < 128);
  for (int frame = 4; frame < 13; ++frame) {
    meter.end_frame(frame * 1000, 1000);
  }
  CHECK(meter.levels()[0] == 0);
}

TEST_CASE("The fluorescent games light up, change and beep", "[vfdgames]") {
  for (const auto games : {vfdgames::hmcs40_games(), vfdgames::ucom4_games(), vfdgames::melps4_games()}) {
    for (const vfdgames::Game& game : games) {
      DYNAMIC_SECTION(game.id) {
        TestMachine machine("vfdgames", std::string(game.id));
        machine.run(100); // some take a key that is down as the power comes on for something else
        std::vector<std::uint8_t> before = figures(machine);
        int changes = 0;
        int most = 0;
        bool heard = false;
        for (int turn = 0; turn < 40; ++turn) {
          const auto& key = game.keys[static_cast<std::size_t>(turn) % game.keys.size()];
          // A key on the chip's reset line only once: Frogger's opening tune is longer than a round of the keys.
          if (key.pins != "RESET" || turn < static_cast<int>(game.keys.size())) {
            machine.press({std::string(key.control)}, 8, 0);
          }
          for (int frame = 0; frame < 16; ++frame) {
            machine.run(1);
            heard = heard || audible(machine);
          }
          const auto now = figures(machine);
          changes += now != before ? 1 : 0;
          most =
              std::max(most, static_cast<int>(std::ranges::count_if(now, [](std::uint8_t bits) { return bits != 0; })));
          before = now;
        }
        CHECK(most >= 3);
        CHECK(changes >= 3);
        CHECK(heard);
      }
    }
  }
}

TEST_CASE("The fluorescent games: the same after going back to a state", "[vfdgames][determinism]") {
  for (const char* model : {"cpacman", "cdkong", "pairmtch", "galaxy2", "tmtennis", "eturtles", "cfrogger"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("vfdgames", model);
      check_replay(machine, 400, [&](int frame) {
        const std::string key = std::string(model) == "tmtennis" ? "Skill Switch" : "P1 Right";
        return frame % 40 < 10 ? std::vector<std::string>{key} : std::vector<std::string>{};
      });
    }
  }
}

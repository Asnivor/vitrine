// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Tomy Tutor, the Pyuuta and the Pyuuta Jr with their own ROMs: the menus, BASIC, a cartridge, a tape recorded and
// read back, and savestates. The processor has its own tests ([tms9995]).

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

constexpr int kStartFrames = 240;

int colours(TestMachine& machine) {
  const auto video = machine.session().core().video();
  std::set<std::uint32_t> seen;
  for (int y = 0; y < video.height; ++y) {
    for (int x = 0; x < video.width; ++x) {
      seen.insert(video.pixels[static_cast<std::ptrdiff_t>(y) * video.pitch + x]);
    }
  }
  return static_cast<int>(seen.size());
}

} // namespace

TEST_CASE("Tomy Tutor: each model starts and shows its title", "[tutor][local]") {
  for (const std::string model : {"Tutor", "Pyuuta", "PyuutaJr"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("tutor", model);
      machine.run(kStartFrames);
      CHECK(machine.lit_pixels() > 1000);
      CHECK(colours(machine) > 2);
      check_controls(machine);
    }
  }
}

// The picture is in thirds, each with its own copy of the letters, which the ROM writes with the picture on.
TEST_CASE("Tomy Tutor: none of the title's letters lose bytes on their way to the video chip", "[tutor][local]") {
  TestMachine machine("tutor", "Tutor");
  machine.run(kStartFrames);
  constexpr int kThird = 0x800;
  constexpr int kLetterA = 0x21 * 8;
  constexpr int kLetters = 26 * 8;
  int different = 0;
  int drawn = 0;
  for (int at = kLetterA; at < kLetterA + kLetters; ++at) {
    const auto first = machine.peek(static_cast<std::uint16_t>(at), "VRAM");
    drawn += first != 0 ? 1 : 0;
    for (const int third : {1, 2}) {
      different += machine.peek(static_cast<std::uint16_t>(at + third * kThird), "VRAM") != first ? 1 : 0;
    }
  }
  CHECK(drawn > kLetters / 2);
  CHECK(different == 0);
}

TEST_CASE("Tomy Tutor: a key goes on from the title", "[tutor][local]") {
  TestMachine machine("tutor", "Tutor");
  machine.run(kStartFrames);
  const int title = machine.lit_pixels();
  machine.press({"Key Enter"}, 8, 60);
  CHECK(machine.lit_pixels() != title);
}

TEST_CASE("Tomy Tutor: the cartridge takes BASIC's place, and repeats if it is small", "[tutor][local]") {
  TestMachine machine("tutor", "Tutor");
  std::vector<std::uint8_t> image(0x2000, 0x12);
  image[0] = 0x34;
  machine.insert("cartridge", image, "small.bin");
  CHECK(machine.peek(0x8000) == 0x34);
  CHECK(machine.peek(0xA000) == 0x34);
  const std::uint8_t system = machine.peek(0x4000);
  std::vector<std::uint8_t> large(0x8000, 0x56);
  large[0] = static_cast<std::uint8_t>(system ^ 0xFF);
  large[0x4000] = 0x78;
  machine.insert("cartridge", large, "large.bin");
  CHECK(machine.peek(0x4000) == (system ^ 0xFF));
  CHECK(machine.peek(0x8000) == 0x78);
}

TEST_CASE("Tomy Tutor: a run replays from a savestate", "[tutor][local]") {
  for (const std::string model : {"Tutor", "Pyuuta", "PyuutaJr"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("tutor", model);
      cores::testing::check_replay(machine, 600, [](int frame) -> std::vector<std::string> {
        if (frame >= 200 && frame < 210) {
          return {"Key Enter"};
        }
        if (frame >= 330 && frame < 340) {
          return {"Key 1"};
        }
        return {};
      });
    }
  }
}

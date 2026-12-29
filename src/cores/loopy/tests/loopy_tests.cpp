// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Loopy with its own cartridges (local). Our own ROM for it is in tests/roms/loopy.

#include "cores/loopy/seal_printer.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;
using cores::loopy::SealPrinter;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kGames = cores::testing::kLocalData / "consoles/loopy";

} // namespace

TEST_CASE("Loopy: a sticker with its own colours, and one with a palette in twice the size", "[loopy]") {
  // A memory whose words are their own places
  const auto word = [](std::uint32_t address) { return address & 0xFFFF; };
  SealPrinter printer;
  printer.print({0x100, 0, 4, 2, 0x01}, word);
  auto picture = printer.printed_picture();
  REQUIRE(picture.pixels != nullptr);
  CHECK(picture.width == 4);
  CHECK(picture.height == 2);
  CHECK(picture.pixels[5] == devices::Rh7500::shown_color(0x10A));
  printer.print({0x100, 0x400, 4, 2, 0x13}, word);
  picture = printer.printed_picture();
  CHECK(picture.width == 8);
  CHECK(picture.height == 4);
  // The fourth byte is 02h, the lower half of 0102h, and stands for the word at 404h.
  CHECK(picture.pixels[7] == devices::Rh7500::shown_color(0x404));
  CHECK(picture.pixels[8 + 6] == picture.pixels[7]);
  printer.begin_frame();
  CHECK(printer.printed_picture().pixels == nullptr);
  CHECK_FALSE(SealPrinter::knows({0, 0, 4, 2, 0x02}));
  CHECK_FALSE(SealPrinter::knows({0, 0, 4, 2, 0x23}));
}

TEST_CASE("Loopy: the same after going back to a state", "[loopy][determinism]") {
  for (const std::string controller : {"pad", "mouse"}) {
    DYNAMIC_SECTION(controller) {
      TestMachine machine("loopy", "", {{"controller", controller}});
      machine.insert_file("cartridge", kGames / "animelnd/animelnd.bin");
      const std::string button = controller == "pad" ? "P1 A" : "P1 Mouse Left";
      cores::testing::check_replay(machine, 600, [&button](int frame) {
        return frame % 40 < 6 ? std::vector<std::string>{button} : std::vector<std::string>{};
      });
    }
  }
}

TEST_CASE("Loopy: cartridges start, with either ROM", "[loopy]") {
  for (const std::string set : {"animelnd", "chakrakun", "dreamchg", "harihari", "lupiton", "nigaoart", "pccllect",
                                "wanwanam", "vswordp", "loopytwn", "ltlromance"}) {
    DYNAMIC_SECTION(set) {
      std::error_code none;
      std::vector<std::filesystem::path> chips;
      for (const auto& entry : std::filesystem::directory_iterator(kGames / set, none)) {
        chips.push_back(entry.path());
      }
      if (chips.empty()) {
        SKIP("Local software is missing: " << set);
      }
      std::ranges::sort(chips, {}, [](const std::filesystem::path& path) { return path.extension(); });
      std::vector<std::uint8_t> image;
      for (const auto& chip : chips) {
        const auto bytes = cores::testing::read_file(chip);
        image.insert(image.end(), bytes.begin(), bytes.end());
      }
      TestMachine machine("loopy", "");
      machine.insert("cartridge", image, set + ".bin");
      const auto dark = machine.picture();
      CHECK(machine.run_until([&] { return machine.rows_changed(dark) > 60; }, 1500));
    }
  }
}

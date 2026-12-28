// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Sega Pico with books (local). Its own test book is in tests/roms/pico.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kBooks = cores::testing::kLocalData / "consoles/pico/unpacked";

} // namespace

TEST_CASE("Pico: books start, and their pages turn", "[pico]") {
  const std::vector<std::pair<const char*, const char*>> books = {
      {"pico_us", "101dalma"}, {"pico_us", "sonicgam"}, {"pico_us", "tailsmmu"}, {"pico_us", "crayola"},
      {"pico_us", "mickuts"},  {"pico_eu", "pocahont"}, {"pico_eu", "tailsmm"},  {"pico_jp", "donaldts"},
      {"pico_jp", "ecc1"},     {"pico_jp", "sonigamj"}, {"pico_jp", "pokehkk"},  {"pico_jp", "bugslife"},
      {"pico_us", "alpongka"},
  };
  for (const auto& [model, book] : books) {
    DYNAMIC_SECTION(book) {
      TestMachine machine("pico", model);
      machine.insert_file("cartridge", kBooks / (std::string(book) + ".md"));
      machine.run(1000);
      CHECK(machine.lit_pixels() > 1000);
      const auto before = machine.picture();
      machine.press({"P1 Next Page"}, 8, 400);
      CHECK(machine.rows_changed(before) > 20);
    }
  }
}

TEST_CASE("Copera: its books start, and play", "[pico][copera]") {
  const std::filesystem::path books = cores::testing::kLocalData / "consoles/copera/unpacked";
  for (const char* book :
       {"aliceosh", "copechik", "copekono", "doremi", "melody", "mikeatmw", "ottokata", "outacanv", "timemach"}) {
    DYNAMIC_SECTION(book) {
      TestMachine machine("pico", "copera");
      machine.insert_file("cartridge", books / (std::string(book) + ".md"));
      machine.run(1000);
      CHECK(machine.lit_pixels() > 1000);
      const auto before = machine.picture();
      machine.press({"P1 Next Page"}, 8, 400);
      CHECK(machine.rows_changed(before) > 20);
    }
  }
}

TEST_CASE("Copera: the same after going back to a state", "[pico][copera][determinism]") {
  TestMachine machine("pico", "copera");
  machine.insert_file("cartridge", cores::testing::kLocalData / "consoles/copera/unpacked/doremi.md");
  cores::testing::check_replay(machine, 1000, [](int frame) {
    return frame % 300 == 200 ? std::vector<std::string>{"P1 Next Page"}
           : frame % 40 < 6   ? std::vector<std::string>{"Piano E4"}
                              : std::vector<std::string>{"P1 Right"};
  });
}

TEST_CASE("Pico: the same after going back to a state", "[pico][determinism]") {
  TestMachine machine("pico", "pico_us");
  machine.insert_file("cartridge", kBooks / "sonicgam.md");
  cores::testing::check_replay(machine, 1000, [](int frame) {
    return frame % 300 == 200 ? std::vector<std::string>{"P1 Next Page"}
           : frame % 40 < 6   ? std::vector<std::string>{"P1 Pen Button"}
                              : std::vector<std::string>{"P1 Right"};
  });
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Our own test ROMs (tests/roms): every core tested without anyone's firmware, to the same digests on every platform.

#include "cores/registry.h"
#include "host/testrom/test_rom.h"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <set>
#include <string>

using namespace vitrine;

namespace {
const auto kRoms = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "roms";
}

// In parts, which can run at the same time: all of them take twenty minutes one after another.
constexpr int kParts = 24;
TEMPLATE_TEST_CASE_SIG("Our test ROMs give the pinned picture, sound and memory on every platform", "[testrom][golden]",
                       ((int kPart), kPart), 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20,
                       21, 22, 23) {
  static_assert(kPart < kParts);
  const auto folders = host::find_test_roms(kRoms);
  REQUIRE_FALSE(folders.empty());
  int number = 0; // of the case, over all the ROMs
  for (const auto& folder : folders) {
    const auto rom = host::load_test_rom(folder);
    const auto* factory = cores::find_core(rom.core);
    INFO(folder.filename().string());
    REQUIRE(factory != nullptr);
    for (const auto& c : rom.cases) {
      if (number++ % kParts != kPart) {
        continue;
      }
      const auto result = host::run_test_rom(*factory, rom, c);
      std::string faults;
      for (const auto& fault : result.faults) {
        faults += "\n  " + fault;
      }
      INFO(c.name << faults);
      CHECK(result.faults.empty());
    }
  }
}

TEST_CASE("Every core has a test ROM or is listed as missing one", "[testrom][allcores]") {
  std::set<std::string> with_rom;
  for (const auto& folder : host::find_test_roms(kRoms)) {
    with_rom.insert(host::load_test_rom(folder).core);
  }
  std::set<std::string> missing;
  std::ifstream list(kRoms / "missing.txt");
  for (std::string line; std::getline(list, line);) {
    if (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }
    if (!line.empty() && line.front() != '#') {
      missing.insert(line);
    }
  }
  for (const auto* core : cores::all_cores()) {
    const auto& id = core->info().id;
    if (core->firmware().empty()) {
      continue; // nothing of anyone's is needed to test it
    }
    INFO(id << ": write its test ROM (tests/roms/README.md)");
    CHECK(with_rom.contains(id) != missing.contains(id));
    missing.erase(id);
  }
  for (const auto& id : missing) {
    INFO(id << " is listed in tests/roms/missing.txt, but there is no such core, or it needs no firmware");
    CHECK(false);
  }
}

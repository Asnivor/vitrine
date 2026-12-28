// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Profi (docs/zxspectrum.md). They need the machine's ROMs and disks, which are local only
// (tests/data/local/firmware/zxspectrum and tests/data/local/zxclones3/profi), and skip without them. The logic alone
// is tested by tests/roms/zxspectrum.

#include "cores/shared/tests/test_machine.h"
#include "cores/zxspectrum/tests/spectrum_screen.h"
#include "host/typing/loading.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

using namespace vitrine;
using cores::testing::kLocalData;
using cores::testing::TestMachine;
using cores::zx::testing::play;
using cores::zx::testing::shows;

namespace {

const std::filesystem::path kMedia = kLocalData / "zxclones3";
const std::string kScreen = "RAM - BANK 5 (Screen)";

std::vector<std::uint8_t> media(const std::string& name) {
  if (!std::filesystem::exists(kMedia / name)) {
    SKIP("Local media is missing: " << name);
  }
  return cores::testing::read_file(kMedia / name);
}

TestMachine::Sync profi(const std::string& rom) {
  return {{"machine", std::string("Profi")}, {"joystick1", std::string("NULL")}, {"profi_rom", rom}};
}

std::string script_for(const std::string& name, const std::vector<std::uint8_t>& image) {
  const auto* factory = cores::find_core("zxspectrum");
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("machine", std::string("Profi"));
  return host::loading_script(*factory, sync, name, image);
}

std::size_t colours(TestMachine& machine) {
  const auto picture = machine.picture();
  return std::set(picture.begin(), picture.end()).size();
}

} // namespace

TEST_CASE("Profi: 48 BASIC from its menu", "[zx][profi]") {
  TestMachine machine("zxspectrum", "", profi("Condor"));
  play(machine, "~1300{Caps Shift+7}~10{Caps Shift+7}~10{Caps Shift+7}~10\n~150P2+2\n", 20);
  CHECK(shows(machine, "4 ", "ROM - 48K BASIC", kScreen));
  CHECK(shows(machine, "0 OK, 0:1", "ROM - 48K BASIC", kScreen));
}

TEST_CASE("Profi: a CP/M disk starts, and survives a saved state", "[zx][profi]") {
  const std::string name = "hc103.pro";
  const auto disk = media("profi/" + name);
  const auto script = script_for(name, disk);
  REQUIRE_FALSE(script.empty());
  TestMachine machine("zxspectrum", "", profi("Condor"));
  machine.insert("disk", disk, name);
  play(machine, script, 1000);
  // Hop Commander's blue panels, with white, yellow and cyan on them; the menu before it is black and white
  CHECK(colours(machine) >= 5);
  cores::testing::check_replay(machine, 300, [](int frame) {
    return frame % 40 < 4 ? std::vector<std::string>{"Key Down Cursor"} : std::vector<std::string>{};
  });
}

TEST_CASE("Profi: TR-DOS's disk by the script that the shelf types", "[zx][profi]") {
  const std::string name = "kay_demo.trd";
  const auto disk = media("kay/" + name);
  TestMachine machine("zxspectrum", "", profi("Condor"));
  machine.insert("disk", disk, name);
  play(machine, script_for(name, disk), 1500);
  CHECK(colours(machine) >= 4);
}

TEST_CASE("Profi: PQ-DOS starts from its disk on the later board", "[zx][profi]") {
  const auto disk = media("profi/pqdos1.fdi");
  TestMachine machine("zxspectrum", "", profi("PQ-DOS"));
  machine.insert("disk", disk, "pqdos1.fdi");
  machine.run(3700); // the disk turns at its real speed
  CHECK(colours(machine) >= 5);
}

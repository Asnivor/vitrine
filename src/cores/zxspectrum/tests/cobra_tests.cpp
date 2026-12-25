// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The CoBra (docs/zxspectrum.md). They need the machine's ROMs and disks, which are local only
// (tests/data/local/firmware/zxspectrum and tests/data/local/zxclones3/cobra), and skip without them. The logic alone
// is tested by tests/roms/zxspectrum.

#include "cores/shared/tests/test_machine.h"
#include "cores/zxspectrum/tests/spectrum_screen.h"
#include "host/typing/loading.h"

#include <catch2/catch_test_macros.hpp>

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

const std::filesystem::path kMedia = kLocalData / "zxclones3" / "cobra";
const std::string kFont = "ROM - BASIC";
const std::string kScreen = "RAM - 4000-7FFF (Screen)";

std::vector<std::uint8_t> media(const std::string& name) {
  if (!std::filesystem::exists(kMedia / name)) {
    SKIP("Local media is missing: " << name);
  }
  return cores::testing::read_file(kMedia / name);
}

TestMachine::Sync cobra() { return {{"machine", std::string("Cobra")}}; }

std::string script_for(const std::string& name, const std::vector<std::uint8_t>& image) {
  const auto* factory = cores::find_core("zxspectrum");
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("machine", std::string("Cobra"));
  return host::loading_script(*factory, sync, name, image);
}

std::size_t colours(TestMachine& machine) {
  const auto picture = machine.picture();
  return std::set(picture.begin(), picture.end()).size();
}

} // namespace

TEST_CASE("CoBra: BASIC from its boot program", "[zx][cobra]") {
  TestMachine machine("zxspectrum", "", cobra());
  play(machine, "~60{Key B*10}~600P2+2\n", 60);
  CHECK(shows(machine, "4 ", kFont, kScreen));
  CHECK(shows(machine, "0 OK, 0:1", kFont, kScreen));
}

TEST_CASE("CoBra: BASIC's disks by the script that the shelf types, and SAVE", "[zx][cobra]") {
  const std::string name = "basic-games3.td0";
  const auto disk = media(name);
  const auto script = script_for(name, disk);
  REQUIRE(script.find("{Key B*10}") != std::string::npos);
  TestMachine machine("zxspectrum", "", cobra());
  machine.insert("disk", disk, name);
  SECTION("its first program starts") {
    play(machine, script, 600);
    CHECK(colours(machine) >= 5);
  }
  SECTION("a program is saved and loaded again") {
    play(machine, "~60{Key B*10}~600{1}{0}P{4}{2}\n~20S\"X\"\n~400A\n~200J\"X\"\n~400K\n", 60);
    CHECK(shows(machine, "10 PRINT 42", kFont, kScreen));
  }
}

TEST_CASE("CoBra: CP/M on two drives, a file written, and a saved state", "[zx][cobra]") {
  const std::string name = "cpm-utils1.td0";
  const auto disk = media(name);
  const auto second = media("cpm-utils4.td0");
  const auto script = script_for(name, disk);
  REQUIRE(script.find("{Key D*10}") != std::string::npos);
  TestMachine machine("zxspectrum", "", cobra());
  machine.insert("disk", disk, name);
  machine.insert("disk2", second, "cpm-utils4.td0");
  play(machine, script + "~300", 0);
  const auto before = machine.picture();
  cores::testing::check_replay(machine, 200, [](int frame) {
    // DIR, and what it lists
    const std::vector<std::string> keys{"Key D", "Key I", "Key R", "Key Return"};
    const auto key = static_cast<std::size_t>(frame / 10);
    return frame % 10 < 5 && key < keys.size() ? std::vector<std::string>{keys[key]} : std::vector<std::string>{};
  });
  CHECK(machine.picture() != before);
}

TEST_CASE("CoBra: a game from CP/M's disk", "[zx][cobra]") {
  const std::string name = "DISK00.TD0";
  const auto disk = media(name);
  TestMachine machine("zxspectrum", "", cobra());
  machine.insert("disk", disk, name);
  play(machine, script_for(name, disk) + "~900{Caps Shift+Space}~60\n", 600); // the shell's second file, Black Lamp
  CHECK(colours(machine) >= 6);
}

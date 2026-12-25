// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Byte, the Leningrad and the KAY-1024 (docs/zxspectrum.md). They need the machines' ROMs, and the Byte's tapes and
// the KAY's demo, which are local only (tests/data/local/firmware/zxspectrum and tests/data/local/zxclones3), and skip
// without them. The logic alone is tested by tests/roms/zxspectrum.

#include "cores/shared/tests/test_machine.h"
#include "cores/zxspectrum/tests/spectrum_screen.h"
#include "host/typing/loading.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;
using cores::testing::kLocalData;
using cores::testing::TestMachine;
using cores::zx::testing::play;
using cores::zx::testing::shows;

namespace {

const std::filesystem::path kMedia = kLocalData / "zxclones3";

std::vector<std::uint8_t> media(const std::string& name) {
  if (!std::filesystem::exists(kMedia / name)) {
    SKIP("Local media is missing: " << name);
  }
  return cores::testing::read_file(kMedia / name);
}

std::string script_for(const std::string& model, const std::string& name, const std::vector<std::uint8_t>& image) {
  const auto* factory = cores::find_core("zxspectrum");
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("machine", model);
  return host::loading_script(*factory, sync, name, image);
}

} // namespace

TEST_CASE("Spectrum clones: the Byte's and the Leningrad's BASIC", "[zx][clones3]") {
  for (const char* model : {"Byte", "Leningrad"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("zxspectrum", "", {{"machine", std::string(model)}});
      play(machine, "~250P2+2\n", 20);
      CHECK(shows(machine, "4 "));
      CHECK(shows(machine, "0 OK, 0:1"));
    }
  }
}

TEST_CASE("Spectrum clones: a Leningrad's OUT to any port is one to the border", "[zx][clones3]") {
  TestMachine machine("zxspectrum", "", {{"machine", std::string("Leningrad")}});
  machine.run(130);
  const auto white = machine.picture().front();
  // OUT 31,2: the joystick's port to every other machine
  play(machine, "{Extend Mode}~2{Symbol Shift+O}{3}{1},{2}\n", 20);
  CHECK(machine.picture().front() != white);
  TestMachine byte("zxspectrum", "", {{"machine", std::string("Byte")}});
  byte.run(250);
  play(byte, "{Extend Mode}~2{Symbol Shift+O}{3}{1},{2}\n", 20);
  CHECK(byte.picture().front() == white);
}

TEST_CASE("Spectrum clones: a tape made for the Byte loads, and survives a saved state", "[zx][clones3]") {
  const std::string name = "byte/tzx1990_3.Op_polet.tzx";
  const auto tape = media(name);
  TestMachine machine("zxspectrum", "", {{"machine", std::string("Byte")}});
  machine.insert("tape", tape, "Op_polet.tzx");
  play(machine, script_for("Byte", "Op_polet.tzx", tape), 200);
  cores::testing::check_replay(machine, 300, [](int) { return std::vector<std::string>{}; });
  machine.run(400);
  // "Stop the tape, press any key": bright blue paper, the ink changing
  CHECK((machine.peek(0x1800, "RAM - 4000-7FFF (Screen)") & 0x78) == 0x48);
}

TEST_CASE("Spectrum clones: the KAY-1024's menu starts a disk or a tape", "[zx][clones3]") {
  const auto disk = media("kay/kay_demo.trd");
  TestMachine machine("zxspectrum", "", {{"machine", std::string("Kay1024")}, {"joystick1", std::string("NULL")}});
  machine.insert("disk", disk, "kay_demo.trd");
  play(machine, script_for("Kay1024", "kay_demo.trd", disk), 0);
  cores::testing::check_replay(machine, 200, [](int) { return std::vector<std::string>{}; });
  machine.run(600);
  int drawn = 0;
  for (std::uint16_t at = 0; at < 0x1800; ++at) {
    drawn += machine.peek(at, "RAM - BANK 5 (Screen)") != 0 ? 1 : 0;
  }
  CHECK(drawn > 0x400);
}

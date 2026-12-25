// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// ICE Felix's HC computers (docs/zxspectrum.md, "The HCs"): BASIC, their disks, CP/M and the 128K model. They need the
// machines' ROMs and disks, which are local only (tests/data/local/firmware/zxspectrum and
// tests/data/local/zxclones3/hc), and skip without them. The logic alone is tested by tests/roms/zxspectrum.

#include "cores/shared/tests/test_machine.h"
#include "host/shelf/recognise.h"
#include "host/typing/loading.h"
#include "host/typing/typist.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using cores::testing::kLocalData;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kDisks = kLocalData / "zxclones3/hc";

std::vector<std::uint8_t> disk(const std::string& name) {
  if (!std::filesystem::exists(kDisks / name)) {
    SKIP("Local media is missing: " << name);
  }
  return cores::testing::read_file(kDisks / name);
}

// Types a script as the shelf and `run --type` do, and runs for `frames` after it.
void play(TestMachine& machine, std::string_view script, int frames) {
  host::Typist typist(machine.session().core(), "zxspectrum");
  typist.type(script);
  while (typist.busy()) {
    auto input = machine.session().make_input();
    typist.fill(input);
    machine.session().run_frame(input);
  }
  machine.run(frames);
}

std::string script_for(const std::string& model, const std::string& name) {
  const auto* factory = cores::find_core("zxspectrum");
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("machine", model);
  return host::loading_script(*factory, sync, name, disk(name));
}

// Whether BASIC's 8x8 letters (its ROM's, from &3D00) spell `text` anywhere on the screen at &4000.
bool shows(TestMachine& machine, std::string_view text) {
  constexpr int kColumns = 32;
  std::string screen;
  for (int row = 0; row < 24; ++row) {
    for (int column = 0; column < kColumns; ++column) {
      const auto cell = static_cast<std::uint16_t>(0x4000 | (row & 0x18) << 8 | (row & 7) << 5 | column);
      char found = '?';
      for (int glyph = 0; glyph < 96 && found == '?'; ++glyph) {
        bool same = true;
        for (int y = 0; y < 8 && same; ++y) {
          const auto letter = static_cast<std::uint16_t>(0x3D00 + glyph * 8 + y);
          same = machine.peek(letter, "ROM - BASIC") ==
                 machine.peek(static_cast<std::uint16_t>((cell | y << 8) - 0x4000), "RAM - 4000-7FFF (Screen)");
        }
        if (same) {
          found = static_cast<char>(' ' + glyph);
        }
      }
      screen += found;
    }
  }
  INFO(screen);
  CHECK(screen.find(text) != std::string::npos);
  return screen.find(text) != std::string::npos;
}

} // namespace

TEST_CASE("HC computers: each runs its own BASIC", "[zx][hc]") {
  for (const char* model : {"HC85", "HC90", "HC91", "HC2000"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("zxspectrum", "", {{"machine", std::string(model)}});
      play(machine, "~130P2+2\n", 20);
      CHECK(shows(machine, "4 "));
      CHECK(shows(machine, "0 OK, 0:1"));
    }
  }
}

TEST_CASE("HC computers: BASIC's disks list their files and start by themselves", "[zx][hc]") {
  const auto medium = media::open_medium(disk("GEOLATEST.DSK"), "GEOLATEST.DSK");
  REQUIRE_FALSE(medium.volumes.empty());
  REQUIRE(medium.volumes.front().files != nullptr);
  const auto files = medium.volumes.front().files->list();
  REQUIRE(files.size() > 2);
  CHECK(files[0].name == "3Weeks");
  CHECK(files[0].kind.starts_with("BASIC"));
  CHECK_FALSE(medium.volumes.front().files->can_change());

  // no "run" on this one: its first program is loaded by name
  CHECK(script_for("HC2000", "GEOLATEST.DSK") ==
        "~130J{Symbol Shift+B}\"d\"{Symbol Shift+O}{1}{Symbol Shift+O}\"3{Caps Shift+W}eeks\"\n");
  CHECK(script_for("HC2000", "ALBA8.DSK") == "~130R\n");
}

TEST_CASE("HC computers: CP/M starts from the ROM and the disk", "[zx][hc]") {
  struct Boot {
    const char* model;
    const char* disk;
  };
  // the HC-91's CP/M takes 40-track disks and the HC-2000's 80-track ones
  for (const auto& [model, name] : {Boot{"HC91", "CPM91.DSK"}, Boot{"HC2000", "CPM22-HC.DSK"}}) {
    DYNAMIC_SECTION(model) {
      const auto image = disk(name);
      TestMachine machine("zxspectrum", "", {{"machine", std::string(model)}, {"hc_interface", true}});
      machine.insert("disk", image, name);
      play(machine, script_for(model, name), 400);
      const std::string low = "RAM - 0000-3FFF";
      CHECK(machine.peek(0x0000, low) == 0xC3); // the jump to the BIOS's warm start, and to the BDOS
      CHECK(machine.peek(0x0005, low) == 0xC3);
      CHECK(host::recognise(kDisks / name, name, image, image.size()).machines.front().preset ==
            (std::string_view(model) == "HC91" ? "hc91-disk" : "hc2000"));
    }
  }
}

TEST_CASE("HC computers: a disk being read survives a saved state", "[zx][hc]") {
  const auto image = disk("ALBA8.DSK");
  TestMachine machine("zxspectrum", "", {{"machine", std::string("HC2000")}});
  machine.insert("disk", image, "ALBA8.DSK");
  play(machine, "~130R\n", 40);
  cores::testing::check_replay(machine, 200, [](int) { return std::vector<std::string>{}; });
}

TEST_CASE("HC-91+: a 128 whose video doesn't hold the processor", "[zx][hc]") {
  TestMachine machine("zxspectrum", "", {{"machine", std::string("HC128")}});
  TestMachine sinclair("zxspectrum", "", {{"machine", std::string("ZXSpectrum128")}});
  machine.run(300);
  sinclair.run(300);
  // the same editor and menu, and from it the maker's own BASIC
  for (std::uint16_t cell = 0; cell < 0x1B00; ++cell) {
    REQUIRE(machine.peek(cell, "RAM - BANK 5 (Screen)") == sinclair.peek(cell, "RAM - BANK 5 (Screen)"));
  }
  CHECK(machine.peek(0, "ROM - 48K BASIC") == 0xF3);
}

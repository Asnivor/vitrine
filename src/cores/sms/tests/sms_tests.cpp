// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Mark III and the Master System with their cartridges and their ROMs (local). Their own test cartridge is in
// tests/roms/sms.

#include "cores/shared/tests/test_machine.h"
#include "cores/sms/controllers.h"
#include "support/temp_path.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/sms/unpacked";
const std::filesystem::path kGearCartridges = cores::testing::kLocalData / "consoles/gamegear/unpacked";
const TestMachine::Sync kNoRom = {{"bios", std::string("None")}};

} // namespace

TEST_CASE("Sports Pad: export and Japanese movement", "[sms]") {
  emu::ControllerDefinition controller("Test");
  cores::sms::Port port(controller, 1, false);
  emu::InputFrame input(controller);
  input.set_pressed(*controller.find_button("P1 Left"), true);
  port.plug(cores::sms::PortDevice::Ball);
  port.sample(input);
  port.set_th(false, 0);
  port.set_th(true, 1);
  CHECK((port.lines(1) & 0x0F) == 0x06);

  port.plug(cores::sms::PortDevice::BallJapan);
  CHECK(port.lines(179) == 0x16);
  CHECK(port.lines(4 * 179) == 0x3F);
  input.set_pressed(*controller.find_button("P1 B2"), true);
  port.sample(input);
  CHECK(port.lines(4 * 179) == 0x3D); // the buttons come on the lines of up and down
}

TEST_CASE("Master System: a cartridge of each board starts", "[sms]") {
  // Sega's own, without banks, with RAM; Codemasters'; the Korean ones; the collections
  for (const char* name : {"sonic.ic1", "alexkidd.bin", "pstar.ic2", "ultima4.ic1", "fantdizz.bin", "micromac.bin",
                           "sangoku3.bin", "wonsiin.bin", "f1spirit.bin", "nemesis.bin", "janggun.bin", "hicom3a.sms",
                           "game188.bin", "4pak.bin", "fatetris.bin", "supcol.sms"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("sms", "gamboy", kNoRom);
      machine.insert_file("cartridge", kCartridges / name);
      machine.run(500);
      const auto before = machine.picture();
      const auto lit = machine.lit_pixels();
      machine.press({"P1 B1"}, 10, 200);
      machine.press({"P1 B1"}, 10, 300);
      CHECK(std::max(lit, machine.lit_pixels()) > 1000); // some are black between two pictures at either time
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}

TEST_CASE("Master System: each console starts by its own ROM", "[sms]") {
  if (!std::filesystem::exists(cores::testing::kLocalData / "firmware/sms")) {
    SKIP("Sega's own ROMs aren't here, and the console starts without them");
  }
  for (const char* model : {"sms", "sms_pal", "sms2", "sms2_pal", "sms_jp", "gamboy", "gamboy2"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("sms", model);
      machine.run(400);
      CHECK(machine.lit_pixels() > 500); // it asks for a cartridge, or has a game
      // the western ones take no cartridge without the mark that only theirs have
      const bool western = std::string_view(model).starts_with("sms") && std::string_view(model) != "sms_jp";
      machine.insert_file("cartridge", kCartridges / (western ? "alexkidd.bin" : "alexkidd_3.ic1"));
      machine.run(700);
      const auto before = machine.picture();
      machine.press({"P1 B1"}, 10, 200);
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}

TEST_CASE("Game Gear: a cartridge of each board starts", "[sms]") {
  // Sega's own; with a serial memory; Codemasters'; and two that make a Master System of it
  for (const char* name : {"sonic.gg", "wsb95.gg", "micromac.gg", "castlill.gg", "fantdizz.gg"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("sms", "gg", kNoRom);
      machine.insert_file("cartridge", kGearCartridges / name);
      machine.run(500);
      CHECK(machine.session().core().video().width == 160);
      const auto before = machine.picture();
      const auto lit = machine.lit_pixels();
      machine.press({"Start"}, 10, 200);
      machine.press({"P1 B1"}, 10, 300);
      CHECK(std::max(lit, machine.lit_pixels()) > 1000);
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}

TEST_CASE("Game Gear: a Master System's cartridge in the adaptor, by its name", "[sms]") {
  const auto rom = cores::testing::read_file(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/sms/sms.bin");
  // It looks at port 3Fh for where the console is from, which is there for a Master System's cartridge only.
  for (const auto& [name, japan] : {std::pair{"test.sms", false}, std::pair{"test.gg", true}}) {
    TestMachine machine("sms", "gg", kNoRom);
    machine.insert("cartridge", rom, name);
    machine.run(400);
    constexpr std::uint16_t kReport = 0x200;
    std::string report;
    for (std::uint16_t place = kReport; place < kReport + 0x100; ++place) {
      report.push_back(static_cast<char>(machine.peek(place, "RAM")));
    }
    CHECK((report.find("ASIA") != std::string::npos) == japan);
  }
}

TEST_CASE("Game Gear: the same after going back to a state", "[sms][determinism]") {
  TestMachine machine("sms", "gg", kNoRom);
  machine.insert_file("cartridge", kGearCartridges / "sonic.gg");
  cores::testing::check_replay(machine, 1200, [](int frame) {
    return frame % 90 < 8 ? std::vector<std::string>{"Start"} : std::vector<std::string>{"P1 Right", "P1 B2"};
  });
}

TEST_CASE("Master System: the same after going back to a state", "[sms][determinism]") {
  TestMachine machine("sms", "mark3");
  machine.insert_file("cartridge", kCartridges / "outrun.ic1");
  cores::testing::check_replay(machine, 1200, [](int frame) {
    return frame % 90 < 8 ? std::vector<std::string>{"P1 B1"} : std::vector<std::string>{"P1 Right", "P1 B2"};
  });
}

TEST_CASE("Master System: the file of saved games, when a state is loaded", "[sms][saveramfile]") {
  // Counts frames in the cartridge's battery memory.
  const auto counter = [](std::uint8_t number) {
    constexpr auto kProgram = std::to_array<std::uint8_t>({
        0xF3,             // DI
        0x3E, 0x08,       // LD A,8
        0x32, 0xFC, 0xFF, // LD (FFFCh),A : the memory at 8000h
        0x21, 0x00, 0x80, // LD HL,8000h
        0xDB, 0xBF,       // wait: IN A,(BFh)
        0x07,             // RLCA
        0x30, 0xFB,       // JR NC,wait
        0x34,             // INC (HL)
        0x18, 0xF8        // JR wait
    });
    std::vector<std::uint8_t> rom(0x8000, number);
    std::ranges::copy(kProgram, rom.begin());
    return rom;
  };
  struct Folder {
    std::filesystem::path path = test::temp_path("sms-saves.dir");
    ~Folder() {
      std::error_code ec;
      std::filesystem::remove_all(path, ec);
    }
  } const folder;
  const auto file = folder.path / "saves.sav";

  TestMachine machine("sms", "gamboy", kNoRom);
  auto& session = machine.session();
  session.keep_save_ram_in(file);
  session.insert_media(0, counter(1), "one.sms");
  machine.run(20);
  const auto early = session.save_state();
  session.insert_media(0, counter(2), "two.sms");
  machine.run(20);
  session.insert_media(0, counter(1), "one.sms");
  machine.run(20);
  const auto newest = *session.save_ram();
  REQUIRE_FALSE(newest.empty());

  session.load_state(early);
  CHECK(cores::testing::read_file(file) == newest); // kept first
  CHECK(session.save_ram()->size() == newest.size()); // with the other game's, of which the state knew nothing
  CHECK(*session.save_ram() != newest);
  CHECK(session.save_state() != early);
  session.update_save_ram(true);
  CHECK(cores::testing::read_file(file) == *session.save_ram());
  std::vector<std::filesystem::path> older;
  for (const auto& entry : std::filesystem::directory_iterator(folder.path / "older")) {
    older.push_back(entry.path());
  }
  REQUIRE(older.size() == 1);
  CHECK(cores::testing::read_file(older[0]) == newest);
}

TEST_CASE("Master System: the picture of a television", "[sms]") {
  TestMachine machine("sms", "gamboy", kNoRom);
  machine.insert_file("cartridge", kCartridges / "sonic.ic1");
  machine.run(900);
  const auto clean = machine.picture();
  const auto before = machine.session().core().video();
  auto settings = machine.session().settings();
  CHECK(settings.get_string("signal") == "Clean");
  settings.set("signal", "Composite");
  machine.session().put_settings(settings); // changes what is on the screen at once
  const auto after = machine.session().core().video();
  CHECK(after.width == before.width);
  CHECK(after.height == before.height);
  CHECK(machine.rows_changed(clean) > 100);
  machine.run(2);
  CHECK(machine.lit_pixels() > 1000);
}

TEST_CASE("Master System: the 3-D glasses are worn for the 3-D games only", "[sms]") {
  const auto fill = [](TestMachine& machine, const char* glasses) {
    auto settings = machine.session().settings();
    settings.set("glasses", std::string(glasses));
    machine.session().put_settings(settings);
    return machine.picture();
  };
  TestMachine flat("sms", "sms", kNoRom);
  flat.insert_file("cartridge", kCartridges / "sonic.ic1");
  flat.run(900);
  const auto unworn = fill(flat, "Off");
  for (const char* glasses : {"Left", "Right", "Red"}) {
    CAPTURE(glasses);
    CHECK((fill(flat, glasses) == unworn));
  }
  TestMachine deep("sms", "sms", kNoRom);
  deep.insert_file("cartridge", kCartridges / "sharr3d.ic1");
  CHECK(deep.session().settings().get_string("glasses") == "Left");
  deep.run(900);
  const auto left = fill(deep, "Left");
  const auto right = fill(deep, "Right");
  const auto both = fill(deep, "Red");
  CHECK((left != right));
  CHECK((both != left));
  CHECK((both != right));
  cores::testing::check_replay(deep, 300, [](int) { return std::vector<std::string>{}; });
}

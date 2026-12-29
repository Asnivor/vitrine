// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/amiga/action_replay.h"

#include "cores/registry.h"
#include "cores/shared/tests/test_machine.h"
#include "host/core_settings.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

using namespace vitrine;
using cores::amiga::ActionReplay;

namespace {

constexpr std::uint32_t kOutside = 0x20000, kInside = 0x400100;

std::vector<std::uint8_t> numbered_rom() {
  std::vector<std::uint8_t> rom(0x20000);
  for (std::size_t i = 0; i < rom.size(); ++i) {
    rom[i] = static_cast<std::uint8_t>(i / 2 % 251);
  }
  return rom;
}

} // namespace

TEST_CASE("Action Replay: its button brings its ROM over the chip RAM until the ROM lets go", "[amiga][actionreplay]") {
  ActionReplay cartridge(numbered_rom());
  std::uint16_t value = 0;
  CHECK_FALSE(cartridge.read(0x400010, kOutside, value)); // nothing to see before
  cartridge.press_button();
  REQUIRE(cartridge.interrupts());
  CHECK_FALSE(cartridge.read(0x7C, kOutside, value)); // not yet acknowledged
  cartridge.acknowledge();
  CHECK_FALSE(cartridge.interrupts());

  REQUIRE(cartridge.read(0x7C, kOutside, value));
  CHECK(value == 0x3E3E);
  REQUIRE(cartridge.read(0x420010, kInside, value)); // 128 KB, twice
  CHECK(value == 0x0808);
  REQUIRE(cartridge.read(0x400002, kInside, value));
  CHECK(value == 0); // the button
  CHECK_FALSE(cartridge.write(0x100, kInside, 0x1234, true, true)); // writing always reaches the chip RAM

  REQUIRE(cartridge.write(0x440000, kInside, 0x1234, true, true));
  REQUIRE(cartridge.write(0x440001, kInside, 0x5656, false, true));
  REQUIRE(cartridge.read(0x450000, kInside, value)); // 64 KB, four times
  CHECK(value == 0x1256);
  cartridge.note_register(0xDFF180, 0x0F0F);
  REQUIRE(cartridge.read(0x44F180, kInside, value));
  CHECK(value == 0x0F0F);

  REQUIRE(cartridge.write(0x400006, kInside, 0, true, true));
  CHECK_FALSE(cartridge.read(0x7C, kInside, value)); // the chip RAM again
  REQUIRE(cartridge.write(0x400000, kInside, 3, true, true));
  CHECK(cartridge.read(0x400010, kInside, value)); // its last instructions still run
  CHECK_FALSE(cartridge.read(kOutside, kOutside, value));
  CHECK_FALSE(cartridge.read(0x400010, kOutside, value));
}

TEST_CASE("Action Replay: it interrupts as Kickstart starts after a reset, and at a breakpoint", "[amiga][actionreplay]") {
  ActionReplay cartridge(numbered_rom());
  std::uint16_t value = 0;
  CHECK_FALSE(cartridge.write(0x8, 0xFC0142, 0, true, true));
  REQUIRE(cartridge.interrupts());
  cartridge.acknowledge();
  REQUIRE(cartridge.read(0x400002, kInside, value));
  CHECK(value == 3);
  REQUIRE(cartridge.write(0x400006, kInside, 0, true, true));
  REQUIRE(cartridge.write(0x400000, kInside, 3, true, true)); // breakpoints on
  CHECK_FALSE(cartridge.write(0x8, kOutside, 0, true, true)); // once a reset only
  CHECK_FALSE(cartridge.interrupts());

  CHECK_FALSE(cartridge.read(0xBFE001, kOutside, value)); // a program reading the mouse's button
  CHECK_FALSE(cartridge.interrupts());
  CHECK_FALSE(cartridge.read(0xBFE001, 0x380, value));
  REQUIRE(cartridge.interrupts());
  cartridge.acknowledge();
  REQUIRE(cartridge.read(0x400002, kInside, value));
  CHECK(value == 1);
}

TEST_CASE("Amiga 500: the Action Replay stops Kickstart at its button and goes back to it (local)",
          "[amiga][actionreplay][amigaboot]") {
  for (const char* cartridge : {"ar3", "ar2"}) {
    CAPTURE(cartridge);
    cores::testing::TestMachine machine("amiga", "a500", {{"cartridge", std::string(cartridge)}});
    auto* bus = machine.session().core().service<emu::MemoryDomains>()->find("System Bus");
    REQUIRE(bus != nullptr);
    const auto shown = [&] { // its ROM's title, seen while it is there
      std::string title;
      for (std::uint32_t address = 0x400004; address < 0x400011; ++address) {
        title += static_cast<char>(bus->peek(address));
      }
      return title == "ACTION REPLAY";
    };
    machine.run(400);
    CHECK_FALSE(shown());
    machine.press({"Freeze"});
    machine.run(150);
    CHECK(shown());
    machine.press({"Key X"});
    machine.press({"Key Return"});
    machine.run(100);
    CHECK_FALSE(shown());
    machine.press({"Freeze"});
    machine.run(150);
    CHECK(shown());
  }
}

TEST_CASE("Amiga 500 with the Action Replay: a state taken in its monitor replays (local)",
          "[amiga][actionreplay][amigastate]") {
  cores::testing::TestMachine machine("amiga", "a500", {{"cartridge", std::string("ar3")}});
  machine.run(400);
  machine.press({"Freeze"});
  machine.run(120);
  cores::testing::check_replay(machine, 100, [](int frame) -> std::vector<std::string> {
    if (frame % 10 < 5) {
      return {frame < 40 ? "Key D" : "Key Return"};
    }
    return {};
  });
}

TEST_CASE("Amiga: the Action Replay is offered on the A500, A500 Plus and A2000, and its preset is one", "[amiga]") {
  const auto& factory = *cores::find_core("amiga");
  emu::SettingsValues sync(factory.sync_schema());
  REQUIRE(host::apply_preset(factory, sync, "a500-replay"));
  CHECK(sync.get_string("cartridge") == "ar3");
  CHECK(host::fit_to_model(factory, sync).empty());
  sync.set_from_string("model", "a1200");
  host::fit_to_model(factory, sync);
  CHECK(sync.get_string("cartridge") == "none");
}

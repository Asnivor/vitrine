// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/tests/test_machine.h"

#include <algorithm>
#include <set>
namespace {
using namespace vitrine::cores::testing;
bool audible(TestMachine& machine) {
  auto audio = machine.session().core().audio().samples;
  return std::ranges::any_of(audio, [](int value) { return value > 32 || value < -32; });
}
TEST_CASE("Uzebox colour bars, timer, pads, PWM and replay", "[uzebox]") {
  TestMachine machine("uzebox", "");
  for (const auto& [control, binding] : machine.session().factory().default_bindings()) {
    INFO(control);
    CHECK_FALSE(vitrine::host::Binding::parse(binding).empty());
  }
  machine.run(1);
  CHECK(machine.lit_pixels() == 0);
  machine.insert_file("game", std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/uzebox/uzebox.bin");
  machine.run(4);
  CHECK(machine.peek(0, "RAM") == 'A');
  CHECK(machine.peek(16, "RAM") == 'T');
  CHECK(machine.peek(32, "RAM") == 255);
  CHECK(audible(machine));
  auto bars = machine.picture();
  CHECK(bars[100 * 1440 + 120] == 0xffff0000u);
  CHECK(bars[100 * 1440 + 280] == 0xff00ff00u);
  CHECK(bars[100 * 1440 + 440] == 0xff0000ffu);
  machine.run(1);
  CHECK(machine.rows_changed(bars) == 0);
  machine.press({"P1 Start"}, 3, 0);
  CHECK(machine.peek(32, "RAM") == 0);
  CHECK(machine.rows_changed(bars) == 240);
  check_replay(machine, 6, [](int) { return std::vector<std::string>{"P2 B"}; });
}
TEST_CASE("Uzebox validates game media and resets into Intel HEX", "[uzebox]") {
  TestMachine machine("uzebox", "");
  CHECK_THROWS(machine.insert("game", {1, 2}, "bad.uze"));
  CHECK_THROWS(machine.insert("game", {1, 2}, "bad.hex"));
  CHECK_THROWS(machine.insert("game", std::vector<std::uint8_t>(65537), "big.bin"));
  std::string hex = ":02000000FFCF30\n:00000001FF\n";
  machine.insert("game", {hex.begin(), hex.end()}, "loop.hex");
  CHECK(machine.peek(1, "Flash") == 207);
}
TEST_CASE("Uzebox games generate a picture (local)", "[uzebox][local]") {
  for (auto file : {"megatris/megatris.bin", "arkanoid/arkanoid.bin", "bcdash/bc-dash.bin", "2048/2048.bin",
                    "airhockey/airhockey.bin", "atomix/atomix.bin", "smariod/super-mario-demo.bin",
                    "videod/video-demo.bin", "blockboy/blockboy.uze"}) {
    DYNAMIC_SECTION(file) {
      TestMachine machine("uzebox", "");
      machine.insert_file("game", kLocalData / "modern/uzebox" / file);
      bool sound = false;
      for (int i = 0; i < 180; ++i) {
        machine.run(1);
        sound |= audible(machine);
      }
      auto title = machine.picture();
      std::set<std::uint32_t> colours(title.begin(), title.end());
      if (!std::string_view(file).starts_with("bcdash") && !std::string_view(file).starts_with("blockboy")) {
        CHECK(sound);
      }
      CHECK(colours.size() >= 2);
      machine.run(1);
      CHECK(machine.rows_changed(title) < 240);
      if (std::string_view(file).starts_with("megatris")) {
        CHECK(machine.peek(0, "EEPROM") == 0x5a);
        CHECK(machine.peek(1, "EEPROM") == 0x55);
        machine.press({"P1 Start"}, 8, 30);
        CHECK(machine.rows_changed(title) > 180);
        check_replay(machine, 8, [](int) { return std::vector<std::string>{"P1 Right"}; });
      }
    }
  }
}
TEST_CASE("Uzebox SD demo reads sector zero (local)", "[uzebox][local]") {
  TestMachine machine("uzebox", "");
  machine.insert_file("game", kLocalData / "modern/uzebox/sdcardd/sd-card-demo.bin");
  std::vector<std::uint8_t> card(1024 * 1024);
  const std::string marker = "VITRINE SECTOR ZERO";
  std::copy(marker.begin(), marker.end(), card.begin());
  machine.insert("sd", std::move(card), "sd.img");
  machine.run(240);
  auto* ram = machine.session().core().service<vitrine::emu::MemoryDomains>()->main_memory();
  std::string bytes;
  for (int i = 0; i < 4096; ++i) {
    bytes += static_cast<char>(ram->peek(i));
  }
  CHECK(bytes.find(marker) != std::string::npos);
}
} // namespace

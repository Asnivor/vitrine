// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The ZX81's boards for pictures (RAM at 8192, the QS Character Board, Chroma 81), true high resolution, the cursor
// joystick and the ZX Printer.

#include "cores/shared/tests/test_machine.h"
#include "cores/zx81/zx81_graphics.h"
#include "emu/services.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using cores::zx81::PictureBoards;

namespace {

const auto kChroma = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/zx81/chroma/unpacked";

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    SKIP("Missing " + path.filename().string());
  }
  return {std::istreambuf_iterator<char>(file), {}};
}

std::span<const std::uint8_t> bytes_of(std::string_view text) {
  return {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()};
}

struct Setting {
  const char* key;
  emu::SettingValue value;
};

std::unique_ptr<host::Session> boot(std::initializer_list<Setting> settings) {
  const auto* factory = cores::find_core("zx81");
  REQUIRE(factory != nullptr);
  static host::FirmwareManager firmware(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware", {});
  if (!firmware.resolve(factory->firmware()[0]).found()) {
    SKIP("Local ZX81 firmware is missing");
  }
  host::SessionOptions options;
  options.firmware = firmware.provider(factory->firmware());
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("flash_load", true);
  for (const auto& setting : settings) {
    sync.set(setting.key, setting.value);
  }
  return std::make_unique<host::Session>(*factory, sync, emu::SettingsValues(factory->settings_schema()), options);
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

void press(host::Session& s, std::initializer_list<const char*> keys) {
  auto input = s.make_input();
  for (const auto* key : keys) {
    input.set_pressed(*s.controller().find_button(key), true);
  }
  for (int i = 0; i < 6; ++i) {
    s.run_frame(input);
  }
  run(s, 6);
}

void load(host::Session& s) {
  run(s, 150);
  press(s, {"Key J"});
  press(s, {"Key Shift", "Key P"});
  press(s, {"Key Shift", "Key P"});
  press(s, {"Key NewLine"});
}

int count(host::Session& s, std::uint32_t color) {
  const auto view = s.core().video();
  return static_cast<int>(std::count(view.pixels, view.pixels + view.pitch * view.height, color));
}

std::vector<std::uint32_t> picture(host::Session& s) {
  const auto view = s.core().video();
  return {view.pixels, view.pixels + view.pitch * view.height};
}

} // namespace

TEST_CASE("ZX81 picture boards: where their RAM is", "[zx81][boards]") {
  PictureBoards boards;
  CHECK_FALSE(boards.any());
  CHECK(boards.offset(0x2000, false) == -1);
  boards.fit({PictureBoards::LowRam::Characters64, true, true});
  CHECK(boards.any());
  CHECK(boards.offset(0x1FFF, false) == -1);
  CHECK(boards.offset(0x2000, false) == 0x2000);
  CHECK(boards.offset(0xBFFF, false) == 0x3FFF); // the echo
  CHECK(boards.offset(0xBFFF, true) == -1);      // which a RAM pack there covers
  CHECK(boards.offset(0x8400, true) == 0x0400);
  CHECK(boards.offset(0x8800, false) == -1);
  CHECK(boards.offset(0xC7FF, false) == 0x07FF);
}

TEST_CASE("ZX81 picture boards: whose picture a character has", "[zx81][boards]") {
  PictureBoards boards;
  boards.fit({PictureBoards::LowRam::Characters64, true, false});
  CHECK(boards.bitmap(0x1E, 0x26, 3) == 0x0400 + 0x26 * 8 + 3);
  CHECK(boards.bitmap(0x1E, 0xA6, 3) == 0x0600 + 0x26 * 8 + 3);
  CHECK(boards.bitmap(0x0E, 0x26, 3) == -1); // another page of the ROM
  CHECK(boards.bitmap(0x30, 0x26, 3) == 0x3000 + 0x26 * 8 + 3);
  CHECK(boards.bitmap(0x31, 0xA6, 3) == 0x3000 + 0x26 * 8 + 3); // 64 characters: the inverse ones are the same
  boards.fit({PictureBoards::LowRam::Characters128, false, false});
  CHECK(boards.bitmap(0x31, 0x26, 3) == 0x3000 + 0x26 * 8 + 3);
  CHECK(boards.bitmap(0x31, 0xA6, 3) == 0x3200 + 0x26 * 8 + 3);
  CHECK(boards.bitmap(0x30, 0xA6, 3) == 0x3000 + 0x26 * 8 + 3);
}

TEST_CASE("ZX81 picture boards: the Chroma's port and its two modes", "[zx81][boards]") {
  PictureBoards boards;
  boards.fit({PictureBoards::LowRam::None, false, true});
  boards.write(0x26 * 8 + 5, 0x1A);
  boards.write((0x40 | 0x26) * 8 + 5, 0x2B);
  boards.write(0x0123, 0x3C);
  CHECK_FALSE(boards.colors_on());
  boards.write_port(0x25);
  CHECK(boards.colors_on());
  CHECK(boards.border() == 5);
  CHECK(boards.attribute(0xC123, 0x26, 5) == 0x1A);
  CHECK(boards.attribute(0xC123, 0xA6, 5) == 0x2B);
  boards.write_port(0x35);
  CHECK(boards.attribute(0xC123, 0x26, 5) == 0x3C);
  boards.reset();
  CHECK_FALSE(boards.colors_on());
  CHECK(boards.read(0x0123) == 0x3C);
  boards.power_on();
  CHECK(boards.read(0x0123) == 0);
  CHECK(cores::zx81::kChromaColors[0x02] == 0xFFB00000);
  CHECK(cores::zx81::kChromaColors[0x0E] == 0xFFFFFF00);
}

TEST_CASE("ZX81 colour and character files", "[zx81][boards]") {
  constexpr std::string_view kColors = R"(<?xml version="1.0"?>
<colourisation>
  <border><colour>2</colour><bright>1</bright></border>
  <entry code="64" quantity="2" description="Inverse space &amp; more">
    <line index="7"><paper><colour>1</colour><bright>0</bright></paper><ink><colour>6</colour><bright>1</bright></ink></line>
  </entry>
</colourisation>)";
  const auto colors = cores::zx81::read_color_file(bytes_of(kColors));
  CHECK(colors.border == 0x0A);
  CHECK(colors.table[64 * 8 + 7] == 0x1E);
  CHECK(colors.table[65 * 8 + 7] == 0x1E);
  CHECK(colors.table[66 * 8 + 7] == 0xF0);
  CHECK_THROWS(cores::zx81::read_color_file(bytes_of("<colourisation><entry code=\"200\" quantity=\"1\"></entry>")));
  CHECK_THROWS(cores::zx81::read_color_file(bytes_of("not one")));

  constexpr std::string_view kCharacters = R"(<?xml version="1.0"?>
<definition>
  <entry code="1" description="a"><line index="0">10000001</line></entry>
  <entry code="130" description="b"><line index="2">11110000</line></entry>
</definition>)";
  std::vector<std::uint8_t> font(512, 0x55);
  const auto characters = cores::zx81::read_character_file(bytes_of(kCharacters), font);
  CHECK(characters[8] == 0x81);
  CHECK(characters[9] == 0x55);
  CHECK(characters[66 * 8 + 2] == 0x0F); // the board keeps the inverse ones inverted
  CHECK_THROWS(
      cores::zx81::read_character_file(bytes_of("<definition><entry code=\"70\" d=\"\"></entry></definition>"), font));
}

TEST_CASE("ZX81 with Chroma 81 shows Mazogs in its colours, and replays (local)", "[zx81][boards][local]") {
  const auto game = read_file(kChroma / "Mazogs_Colour/Mazogs_Colour.p81");
  const auto s = boot({{"chroma", true}, {"low_ram", std::string("64")}});
  s->core().service<emu::MediaBay>()->insert(0, game, "Mazogs.p81");
  load(*s);
  run(*s, 600);
  CHECK(count(*s, cores::zx81::kChromaColors[1]) > 5000);  // the maze's blue
  CHECK(count(*s, cores::zx81::kChromaColors[6]) > 2000);  // and yellow
  const auto state = s->save_state();
  run(*s, 60);
  const auto shown = picture(*s);
  s->load_state(state);
  run(*s, 60);
  CHECK(picture(*s) == shown);
}

TEST_CASE("ZX81 colour and character files dress Krazy Kong (local)", "[zx81][boards][local]") {
  const auto colors = read_file(kChroma / "KrazyKongColour/KrazyKong.col");
  const auto characters = read_file(kChroma / "KrazyKongChars/KrazyKong.chr");
  const auto s = boot({{"chroma", true}, {"character_board", true}});
  auto* bay = s->core().service<emu::MediaBay>();
  REQUIRE(bay->slots().size() == 3);
  bay->insert(1, colors, "KrazyKong.col");
  bay->insert(2, characters, "KrazyKong.chr");
  run(*s, 150);
  CHECK(count(*s, 0xFF000000) > 60000); // a black border and paper
  auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
  CHECK(bus->peek(0x8400 + 5 * 8) == 0xE0);
  press(*s, {"Reset"});
  run(*s, 150);
  CHECK(count(*s, 0xFF000000) > 60000); // the file's colours come back after a reset
}

TEST_CASE("ZX81 draws true high resolution where the RAM allows it (local)", "[zx81][boards][local]") {
  const auto game = read_file(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/zx81/tosec2021" /
                              "Cross Chase (2020-04-02)(Caruso, Fabrizio)[16K][light][wrx].p");
  int black[2] = {};
  for (const bool fitted : {false, true}) {
    const auto s = boot({{"high_resolution", fitted}});
    s->core().service<emu::MediaBay>()->insert(0, game, "chase.p");
    load(*s);
    run(*s, 700);
    black[fitted ? 1 : 0] = count(*s, 0xFF000000);
  }
  CHECK(black[1] > 500);     // the title's letters
  CHECK(black[1] < 5000);
  CHECK(black[0] > 40000);   // Sinclair's pack: a black screen
}

TEST_CASE("ZX81 cursor joystick presses the cursor keys (local)", "[zx81][local]") {
  const auto s = boot({});
  run(*s, 150);
  // PRINT, then the fire button's 0 and the right's 8
  press(*s, {"Key P"});
  press(*s, {"P1 Button"});
  press(*s, {"P1 Right"});
  press(*s, {"P1 Left"});
  press(*s, {"P1 Down"});
  press(*s, {"P1 Up"});
  press(*s, {"Key NewLine"});
  run(*s, 60);
  auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
  const int file = bus->peek(0x400C) | (bus->peek(0x400D) << 8);
  const std::uint8_t expected[] = {0x24, 0x21, 0x22, 0x23}; // 8567, for BASIC drops the leading 0
  for (int i = 0; i < 4; ++i) {
    CHECK(int(bus->peek(static_cast<std::uint16_t>(file + 1 + i))) == int(expected[i]));
  }
}

TEST_CASE("ZX81 prints its screen on the ZX Printer (local)", "[zx81][zxprinter][local]") {
  const auto s = boot({{"zx_printer", true}});
  REQUIRE(s->printer_dot_width() == 256);
  std::vector<std::uint8_t> rows;
  s->set_printer_dots_sink([&](int, std::span<const std::uint8_t> r) { rows.insert(rows.end(), r.begin(), r.end()); });
  run(*s, 150);
  // 1 PRINT "A" ... as text: the first 512 dots' worth of characters, from the ROM's own pictures
  auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
  const int file = bus->peek(0x400C) | (bus->peek(0x400D) << 8);
  press(*s, {"Key P"}); // PRINT, which fills the bottom line only
  press(*s, {"Key NewLine"});
  run(*s, 30);
  for (int row = 0; row < 20; ++row) {
    for (int column = 0; column < 32; ++column) {
      bus->poke(static_cast<std::uint16_t>(file + 1 + row * 33 + column),
                static_cast<std::uint8_t>(((row * 7 + column) & 0x3F) | ((row & 1) << 7)));
    }
  }
  press(*s, {"Key Z"}); // COPY
  press(*s, {"Key NewLine"});
  run(*s, 1200);
  REQUIRE(rows.size() >= 160 * 32);
  int wrong = 0;
  for (int y = 0; y < 160; ++y) {
    for (int column = 0; column < 32; ++column) {
      const int row = y / 8;
      const int code = (row * 7 + column) & 0x3F;
      const auto bits = static_cast<std::uint8_t>(bus->peek(static_cast<std::uint16_t>(0x1E00 + code * 8 + (y & 7))) ^
                                                  ((row & 1) != 0 ? 0xFF : 0));
      wrong += rows[static_cast<std::size_t>(y * 32 + column)] != bits;
    }
  }
  CHECK(wrong == 0);
}

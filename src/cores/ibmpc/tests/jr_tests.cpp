// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/jr_keyboard_line.h"
#include "cores/ibmpc/jr_video.h"
#include "cores/ibmpc/keyboard_layouts.h"
#include "devices/storage/cartridge/ibm_pcjr/jr_cartridge.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace vitrine::cores::ibmpc {
namespace {

// A gate array and a 6845 set to a mode of 200 lines and 40 or 80 characters, with a border of 1.
struct Screen {
  explicit Screen(JrVideo::Kind video_kind, std::size_t bytes = 0x20000)
      : kind(video_kind), memory(bytes), video(video_kind, JrVideo::Output::kRgb, font, memory) {}

  void gate_array(int index, int value) {
    video.write_port(0x0A, static_cast<std::uint8_t>(index));
    video.write_port(kind == JrVideo::Kind::kPcjr ? 0x0A : 0x0E, static_cast<std::uint8_t>(value));
  }
  void timing(bool wide_band, int rows_per_character) {
    const int scale = wide_band ? 2 : 1;
    const int rows = 200 / rows_per_character;
    const int all_rows = std::min(128, 262 / rows_per_character); // the register has seven bits
    const std::vector<int> registers{57 * scale - 1,
                                     40 * scale,
                                     45 * scale,
                                     10,
                                     all_rows - 1,
                                     262 - all_rows * rows_per_character,
                                     rows,
                                     224 / rows_per_character,
                                     0,
                                     rows_per_character - 1,
                                     0x20,
                                     0,
                                     0,
                                     0,
                                     0,
                                     0};
    for (std::size_t i = 0; i < registers.size(); ++i) {
      video.write_port(4, static_cast<std::uint8_t>(i));
      video.write_port(5, static_cast<std::uint8_t>(registers[i]));
    }
  }
  // The colours of a line of the picture that the display area covers, a dot at a time.
  std::vector<std::uint32_t> line(int number) {
    time += 912LL * 262 * kDotTicks * 4;
    video.run_to(time);
    const auto view = video.video();
    const std::uint32_t border = 0xFF0000AA;
    int top = 0;
    while (std::ranges::all_of(view.row(top), [&](std::uint32_t color) { return color == border; })) {
      ++top;
    }
    const auto row = view.row(top + number);
    const auto left = std::ranges::find_if(row, [&](std::uint32_t color) { return color != border; });
    return {left, left + std::min<std::ptrdiff_t>(640, row.end() - left)};
  }

  JrVideo::Kind kind;
  std::vector<std::uint8_t> font = std::vector<std::uint8_t>(0x4000, 0xF0);
  std::vector<std::uint8_t> memory;
  JrVideo video;
  std::int64_t time = 0;
};

constexpr std::uint32_t kBlack = 0xFF000000;
constexpr std::uint32_t kGreen = 0xFF00AA00;
constexpr std::uint32_t kRed = 0xFFAA0000;
constexpr std::uint32_t kWhite = 0xFFFFFFFF;

} // namespace

TEST_CASE("The PCjr's 320 dots of sixteen colours come from four banks of 8 KB", "[ibmpc][pcjr]") {
  Screen screen(JrVideo::Kind::kPcjr);
  screen.timing(true, 4);
  screen.gate_array(0, 0x1B);
  screen.gate_array(1, 0x0F);
  screen.gate_array(2, 1);
  screen.video.write_port(0x0F, 0xC0 | 2); // the 32 KB from page 2
  screen.memory[0x8000] = 0x2F;            // line 0
  screen.memory[0x8000 + 0x6000] = 0x4F;   // line 3
  const auto first = screen.line(0);
  REQUIRE(first.size() == 640);
  CHECK(first[0] == kGreen);
  CHECK(first[1] == kGreen);
  CHECK(first[2] == kWhite);
  CHECK(first[4] == kBlack);
  const auto fourth = screen.line(3);
  CHECK(fourth[0] == kRed);
  CHECK(screen.line(1)[0] == kBlack);
}

TEST_CASE("A palette register changes the dots from where it is written", "[ibmpc][pcjr]") {
  Screen screen(JrVideo::Kind::kPcjr);
  screen.timing(false, 2);
  screen.gate_array(0, 0x1A); // 160 dots of sixteen colours
  screen.gate_array(2, 1);
  screen.video.write_port(0x0F, 0x40);
  std::ranges::fill(screen.memory, std::uint8_t{0x22});
  CHECK(std::ranges::all_of(screen.line(10), [](std::uint32_t color) { return color == kGreen; }));
  screen.gate_array(0x12, 4);
  CHECK(std::ranges::all_of(screen.line(10), [](std::uint32_t color) { return color == kRed; }));
  // The mask takes bits off before the palette.
  screen.gate_array(1, 0x0D);
  CHECK(std::ranges::all_of(screen.line(10), [](std::uint32_t color) { return color == kBlack; }));
}

TEST_CASE("A PCjr of 64 KB shows its odd bytes twice at the high bandwidth", "[ibmpc][pcjr]") {
  for (const std::size_t bytes : {0x10000, 0x20000}) {
    CAPTURE(bytes);
    Screen screen(JrVideo::Kind::kPcjr, bytes);
    screen.timing(true, 4);
    screen.gate_array(0, 0x1B);
    screen.gate_array(2, 1);
    screen.video.write_port(0x0F, 0xC0);
    screen.memory[0] = 0x44;
    screen.memory[1] = 0x22;
    const auto dots = screen.line(0);
    CHECK(dots[0] == (bytes == 0x10000 ? kGreen : kRed));
    CHECK(dots[4] == kGreen);
  }
}

TEST_CASE("The Tandy keeps the CGA's registers and adds its own", "[ibmpc][tandy]") {
  Screen screen(JrVideo::Kind::kTandy);
  screen.timing(false, 2);
  screen.gate_array(2, 1);
  screen.video.write_port(0x08, 0x0A); // 320 dots of four colours
  screen.video.write_port(0x09, 0x00); // black, green, red, brown
  screen.video.write_port(0x0F, 0xC0); // which the CGA's modes ignore
  screen.memory[0] = 0x6C;             // 1, 2, 3, 0
  screen.memory[0x2000] = 0x80;
  auto dots = screen.line(0);
  CHECK(dots[0] == kGreen);
  CHECK(dots[2] == kRed);
  CHECK(dots[6] == kBlack);
  CHECK(screen.line(1)[0] == kRed);
  screen.gate_array(3, 0x10); // the same bytes as sixteen colours
  screen.memory[0] = 0x24;
  dots = screen.line(0);
  CHECK(dots[0] == kGreen);
  CHECK(dots[4] == kRed);
}

TEST_CASE("The window at B8000h moves over the memory", "[ibmpc][pcjr]") {
  Screen screen(JrVideo::Kind::kPcjr);
  screen.video.write_port(0x0F, 5 << 3);
  CHECK(screen.video.window_address(0xB8123) == 0x14123);
  CHECK(screen.video.window_address(0xBC123) == 0x14123);
}

TEST_CASE("The PCjr's keyboard line carries a start bit, the code and even parity", "[ibmpc][pcjr]") {
  JrKeyboardLine line;
  CHECK_FALSE(line.level(0));
  constexpr std::int64_t kStart = 1'000'000;
  constexpr std::int64_t kHalf = JrKeyboardLine::kBitTime / 2;
  line.send(0x1E, kStart);
  CHECK_FALSE(line.level(kStart - 1));
  std::string first;
  for (int bit = 0; bit < 21; ++bit) {
    const bool early = line.level(kStart + bit * 2 * kHalf + kHalf / 2);
    const bool late = line.level(kStart + bit * 2 * kHalf + kHalf + kHalf / 2);
    first += early == late ? '-' : early ? '1' : '0';
  }
  CHECK(first == "1011110000-----------");
}

TEST_CASE("PCjr cartridges go where they say, or where their size does", "[ibmpc][pcjr]") {
  std::vector<std::uint8_t> game(0x2000, 0x90);
  game[0] = 0x55;
  game[1] = 0xAA;
  devices::JrCartridge cartridge = devices::load_jr_cartridge(game);
  CHECK(cartridge.address == 0xE0000);
  REQUIRE(cartridge.bytes.size() == 0x8000);
  CHECK(cartridge.bytes[0x6001] == 0xAA);

  std::vector<std::uint8_t> titled(512);
  std::ranges::copy(std::string("PCjr Cartridge image file"), titled.begin());
  titled[0x1CE] = 0x00;
  titled[0x1CF] = 0xD0;
  titled.insert(titled.end(), game.begin(), game.end());
  CHECK(devices::load_jr_cartridge(titled).address == 0xD0000);

  // Two ROMs, the first of which is dumped once.
  std::vector<std::uint8_t> two(0xA000, 0x33);
  std::ranges::copy(game, two.begin());
  cartridge = devices::load_jr_cartridge(two);
  CHECK(cartridge.bytes[0x7FFF] == 0x90);
  CHECK(cartridge.bytes[0x8000] == 0x33);
  CHECK_THROWS_AS(devices::load_jr_cartridge(std::vector<std::uint8_t>(1000)), std::runtime_error);
}

TEST_CASE("Each keyboard has its number of keys, a code and a control for each", "[ibmpc]") {
  for (const auto& [kind, count] :
       {std::pair{KeyboardKind::kPc83, 83}, {KeyboardKind::kJr62, 62}, {KeyboardKind::kTandy90, 90}}) {
    std::set<int> codes;
    std::set<std::string> names;
    for (const Key& key : keyboard_keys(kind).keys) {
      if (key.code != 0) {
        codes.insert(key.code);
        names.insert(key.name);
      }
    }
    CHECK(codes.size() == static_cast<std::size_t>(count));
    CHECK(names.size() == static_cast<std::size_t>(count));
  }
}

} // namespace vitrine::cores::ibmpc

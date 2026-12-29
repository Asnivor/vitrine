// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/i82730/i82730.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

constexpr std::uint32_t kIntermediate = 0x100;
constexpr std::uint32_t kBlock = 0x200;
constexpr std::uint32_t kModes = 0x300;
constexpr std::uint32_t kList = 0x400;
constexpr std::uint32_t kStatusRow = 0x480;
constexpr std::uint32_t kFirstRow = 0x500;
constexpr std::uint32_t kSecondRow = 0x600;

constexpr std::uint16_t kEndOfRow = 0x8000;
constexpr std::uint16_t kEndOfFrame = 0x8100;

struct Memory {
  std::map<std::uint32_t, std::uint16_t> words;
  std::uint16_t text_read(std::uint32_t address) { return words[address]; }
  void text_write(std::uint32_t address, std::uint16_t value) { words[address] = value; }
  void put(std::uint32_t address, std::initializer_list<std::uint16_t> values) {
    for (const std::uint16_t value : values) {
      words[address] = value;
      address += 2;
    }
  }
};

// Rows of four lines, in a frame of 40 lines whose field is 8 to 24, with one line between it and the status row.
struct Bench {
  Memory memory;
  devices::I82730<Memory> chip{memory};

  Bench() {
    memory.put(0xFFFFFFFC, {kIntermediate, 0});
    memory.put(kIntermediate, {0x00FF, kBlock, 0, 1});
    memory.put(kBlock + 6, {kList, 0});
    memory.put(kBlock + 22, {0xFFFF});
    memory.put(kBlock + 26, {0xFFFF, 0xFFFF});
    memory.put(kBlock + 30, {kModes, 0, kStatusRow, 0});
    memory.put(kModes, {0,      0x1405, 0x0212, 0x0212, 1,                         // horizontally
                        3,      0x0003, 0x0001, 0x0203, 0x0003, 0x0303, 0x0302, 0, // a row's characteristics
                        39,     2,      8,      24,     0,      0,      0x0001, 0,
                        0xFFF0, 0xFFFF}); // vertically, and the attributes
    memory.put(kList, {kFirstRow, 0, kSecondRow, 0});
    memory.put(kFirstRow, {0x41, 0x42, 0x8200});
    memory.put(kSecondRow, {0x43, kEndOfFrame});
    memory.put(kStatusRow, {kEndOfRow});
  }

  void command(int number) {
    memory.put(kBlock, {static_cast<std::uint16_t>(number << 8 | 0xFF)});
    chip.channel_attention();
  }
  void show() {
    command(4);
    command(1);
  }
  // A frame, as one character for each of its characters on each line: '.' for a line without any.
  std::vector<std::string> frame() {
    std::vector<std::string> lines;
    for (bool ended = false; !ended;) {
      const auto scan = chip.scan();
      std::string text;
      for (const auto& character : scan.characters) {
        text += character.blank ? '-' : static_cast<char>(character.data & 0x7F);
      }
      lines.push_back(scan.field ? text : ".");
      ended = scan.frame_ended;
    }
    return lines;
  }
};

} // namespace

TEST_CASE("i82730: it finds its command block and does as it says", "[i82730]") {
  Bench bench;
  CHECK_FALSE(bench.chip.running());
  bench.command(4);
  CHECK(bench.chip.running());
  CHECK((bench.memory.words[kIntermediate] & 0xFF) == 0);
  CHECK((bench.memory.words[kBlock] & 0xFF) == 0);
  CHECK(bench.chip.timing().line_length == 0x14);
  CHECK(bench.chip.timing().field_start == 2);
  CHECK(bench.chip.timing().field_stop == 0x12);
  CHECK(bench.chip.timing().frame_length == 39);
  CHECK(bench.chip.timing().first_line == 8);
  CHECK(bench.chip.timing().stop_line == 24);
  int words = 0;
  while (bench.chip.wants_bus()) {
    bench.chip.take_bus_word();
    ++words;
  }
  CHECK(words > 23);

  bench.command(8);
  CHECK(bench.memory.words[kBlock + 18] == 0);
  bench.command(1);
  bench.command(8); // taken at the frame's end
  CHECK(bench.memory.words[kBlock + 18] == 0);
  static_cast<void>(bench.frame());
  CHECK(bench.memory.words[kBlock + 18] != 0);
}

TEST_CASE("i82730: rows from a list of strings, and the status row", "[i82730]") {
  Bench bench;
  bench.memory.put(kStatusRow, {0x53, kEndOfRow});
  bench.show();
  const auto lines = bench.frame();
  REQUIRE(lines.size() == 40);
  CHECK(lines[7] == ".");
  CHECK(lines[8] == "AB");
  CHECK(lines[11] == "AB");
  CHECK(lines[12] == "C");
  CHECK(lines[15] == "C");
  CHECK(lines[16] == "."); // the frame's data are at their end
  CHECK(lines[25] == ".");
  CHECK(lines[26] == "S");
  CHECK(lines[29] == "S");
  CHECK(lines[30] == ".");
  CHECK(bench.frame() == lines);
}

TEST_CASE("i82730: an interrupt at the end of a frame", "[i82730]") {
  Bench bench;
  bench.show();
  static_cast<void>(bench.frame());
  CHECK_FALSE(bench.chip.interrupt());
  bench.memory.put(kBlock + 22, {0xFFF7});
  bench.command(6);
  static_cast<void>(bench.frame()); // the mask comes at its end
  static_cast<void>(bench.frame());
  CHECK(bench.chip.interrupt());
  CHECK(bench.memory.words[kBlock + 20] == 0x88);
  bench.chip.reset_interrupt();
  CHECK_FALSE(bench.chip.interrupt());
}

TEST_CASE("i82730: the commands among the characters", "[i82730]") {
  Bench bench;
  SECTION("the same character again") {
    bench.memory.put(kFirstRow, {0x8A03, 0x58, 0x59, 0x8200});
    bench.show();
    CHECK(bench.frame()[8] == "XXXY");
  }
  SECTION("characters that are passed over") {
    bench.memory.put(kFirstRow, {0x8902, 0x41, 0x42, 0x43, 0x8200});
    bench.show();
    CHECK(bench.frame()[8] == "C");
  }
  SECTION("a row that a count ends") {
    bench.memory.put(kFirstRow, {0x8702, 0x41, 0x42, 0x43, 0x8200});
    bench.show();
    CHECK(bench.frame()[8] == "AB");
  }
  SECTION("a row of its own height, and a blank one") {
    bench.memory.put(kFirstRow, {0x8301, 0x0001, 0x41, 0x8200});
    bench.memory.put(kSecondRow, {0x8301, 0x0403, 0x43, kEndOfFrame});
    bench.show();
    const auto lines = bench.frame();
    CHECK(lines[9] == "A");
    CHECK(lines[10] == "-");
    CHECK(lines[13] == "-");
    CHECK(lines[14] == ".");
  }
  SECTION("attributes for the field after them") {
    bench.memory.put(kFirstRow, {0x41, 0x8E00, 0x20, 0x42, 0x8200});
    bench.show();
    CHECK(bench.frame()[8] == "Ab");
  }
  SECTION("one character above another") {
    bench.memory.put(kFirstRow, {0x8B01, 0x55, 0x44, 0x8200});
    bench.show();
    const auto lines = bench.frame();
    CHECK(lines[8] == "U");
    CHECK(lines[9] == "U");
    CHECK(lines[10] == "D");
  }
  SECTION("one that isn't known") {
    bench.memory.put(kFirstRow, {0x9000, 0x41, 0x8200});
    bench.show();
    CHECK(bench.frame()[8] == "A");
    CHECK((bench.chip.status() & 0x40) != 0);
  }
}

TEST_CASE("i82730: a row that scrolls", "[i82730]") {
  Bench bench;
  bench.memory.put(kFirstRow, {0x8403, 0x41, 0x8200});
  bench.show();
  const auto lines = bench.frame();
  CHECK(lines[8] == "-"); // the margin
  CHECK(lines[9] == "A"); // its last line
  CHECK(lines[10] == "C");
}

TEST_CASE("i82730: cursors and attributes", "[i82730]") {
  Bench bench;
  const auto characters = [&](int line) {
    std::vector<devices::I82730<Memory>::Character> found;
    for (bool ended = false; !ended;) {
      const auto scan = bench.chip.scan();
      if (scan.line == line) {
        found.assign(scan.characters.begin(), scan.characters.end());
      }
      ended = scan.frame_ended;
    }
    return found;
  };
  SECTION("a block cursor on the second row") {
    bench.memory.put(kBlock + 26, {0x0100});
    bench.show();
    const auto row = characters(12);
    REQUIRE(row.size() == 1);
    CHECK(row[0].reverse);
    CHECK(row[0].blank);
  }
  SECTION("a cursor that a pin tells of") {
    bench.memory.put(kBlock + 26, {0x0001});
    bench.memory.put(kModes + 42, {0xFFF1});
    bench.show();
    const auto row = characters(8);
    REQUIRE(row.size() == 2);
    CHECK((row[0].data & 0x4000) == 0);
    CHECK((row[1].data & 0x4000) != 0);
  }
  SECTION("reversed by a bit of the character") {
    bench.memory.put(kFirstRow, {0x41, 0x242, 0x8200});
    bench.memory.put(kModes + 42, {0x9FF0});
    bench.show();
    const auto row = characters(8);
    REQUIRE(row.size() == 2);
    CHECK_FALSE(row[0].reverse);
    CHECK(row[1].reverse);
  }
  SECTION("underlined, on the last line but one") {
    bench.memory.put(kFirstRow, {0x241, 0x8200});
    bench.memory.put(kModes + 44, {0xFFF9});
    bench.show();
    CHECK_FALSE(characters(9)[0].reverse);
    const auto row = characters(10);
    CHECK(row[0].reverse);
    CHECK(row[0].blank);
  }
}

TEST_CASE("i82730: a list that never ends stops at the buffer's end", "[i82730]") {
  Bench bench;
  for (std::uint32_t i = 0; i < 300; ++i) {
    bench.memory.words[kFirstRow + i * 2] = 0x41;
  }
  bench.show();
  CHECK(bench.frame()[8].size() == devices::I82730<Memory>::kRowCapacity);
  CHECK((bench.chip.status() & 4) != 0);
}

TEST_CASE("i82730: a state in the middle of a frame", "[i82730]") {
  Bench bench;
  bench.show();
  for (int i = 0; i < 10; ++i) {
    static_cast<void>(bench.chip.scan());
  }
  std::vector<std::byte> state;
  auto writer = emu::StateArchive::writer(state);
  bench.chip.sync_state(writer);
  const auto rest = bench.frame();
  Bench other;
  auto reader = emu::StateArchive::reader(state);
  other.chip.sync_state(reader);
  CHECK(other.frame() == rest);
  CHECK(rest.size() == 30);
}

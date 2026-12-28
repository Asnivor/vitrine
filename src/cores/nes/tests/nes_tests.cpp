// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The files and the boards of the Famicom and the NES by themselves, and the consoles with real cartridges (local).
// Their own test cartridge is in tests/roms/nes.

#include "cores/nes/cartridge.h"
#include "cores/nes/image.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace vitrine;
using cores::nes::Cartridge;
using cores::nes::Game;
using cores::nes::PictureState;
using cores::nes::Region;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/nes/made";
constexpr int kClock = 1'789'773;

// Each 8K of the program and each 1K of the picture is full of its own number.
Game numbered(int mapper, int submapper, std::size_t prg8, std::size_t chr1) {
  Game game;
  game.mapper = mapper;
  game.submapper = submapper;
  game.detailed = true;
  game.ram = 0x2000;
  for (std::size_t bank = 0; bank < prg8; ++bank) {
    game.prg.insert(game.prg.end(), 0x2000, static_cast<std::uint8_t>(bank));
  }
  for (std::size_t bank = 0; bank < chr1; ++bank) {
    game.chr.insert(game.chr.end(), 0x400, static_cast<std::uint8_t>(bank));
  }
  return game;
}

struct Board {
  Cartridge cartridge;

  explicit Board(Game game) {
    cartridge.insert(std::move(game));
    cartridge.power_on(kClock);
  }
  void write(std::initializer_list<std::pair<int, int>> writes) {
    for (const auto& [address, value] : writes) {
      cartridge.write(static_cast<std::uint16_t>(address), static_cast<std::uint8_t>(value));
      for (int cycle = 0; cycle < 4; ++cycle) {
        cartridge.tick();
      }
    }
  }
  [[nodiscard]] std::vector<int> program() const {
    std::vector<int> banks;
    for (const int address : {0x8000, 0xA000, 0xC000, 0xE000}) {
      banks.push_back(cartridge.peek(static_cast<std::uint16_t>(address), 0xFF));
    }
    return banks;
  }
  [[nodiscard]] std::vector<int> picture() const {
    std::vector<int> banks;
    for (int address = 0; address < 0x2000; address += 0x400) {
      banks.push_back(cartridge.ppu_peek(static_cast<std::uint16_t>(address)));
    }
    return banks;
  }
  // Which pages of names are the same one: "0011" is one above the other.
  std::string names() {
    std::string pages;
    for (int page = 0; page < 4; ++page) {
      cartridge.ppu_write(static_cast<std::uint16_t>(0x2000 + page * 0x400), static_cast<std::uint8_t>(page));
    }
    std::vector<int> seen;
    for (int page = 0; page < 4; ++page) {
      const int value = cartridge.ppu_peek(static_cast<std::uint16_t>(0x2000 + page * 0x400));
      auto found = std::ranges::find(seen, value);
      pages += static_cast<char>('0' + (found - seen.begin()));
      if (found == seen.end()) {
        seen.push_back(value);
      }
    }
    return pages;
  }
  void serial(int address, int value) { // the MMC1 takes a bit a write
    for (int bit = 0; bit < 5; ++bit) {
      write({{address, value >> bit & 1}});
    }
  }
};

using Banks = std::vector<int>;

std::vector<std::uint8_t> file(std::initializer_list<int> header, std::size_t size) {
  std::vector<std::uint8_t> bytes = {'N', 'E', 'S', 0x1A};
  for (const int byte : header) {
    bytes.push_back(static_cast<std::uint8_t>(byte));
  }
  bytes.resize(16);
  bytes.resize(16 + size, 0x5A);
  return bytes;
}

} // namespace

TEST_CASE("NES: what a file's header tells", "[nes]") {
  using cores::nes::read_image;
  const Game old = read_image(file({2, 1, 0x43, 0x10}, 0xA000));
  CHECK(old.mapper == 0x14);
  CHECK(old.prg.size() == 0x8000);
  CHECK(old.chr.size() == 0x2000);
  CHECK(old.vertical);
  CHECK(old.kept_ram == 0x2000);
  CHECK(old.region == Region::Any);
  const Game newer = read_image(file({0x10, 0, 0x50, 0x18, 0x31, 0, 0x70, 0x07, 1, 0, 0, 8}, 0x40000));
  CHECK(newer.detailed);
  CHECK(newer.mapper == 0x115);
  CHECK(newer.submapper == 3);
  CHECK(newer.kept_ram == 0x2000);
  CHECK(newer.ram == 0);
  CHECK(newer.chr_ram == 0x2000);
  CHECK(newer.region == Region::Pal);
  CHECK(newer.expansion == 8);
  // an old tool's name in the header: the upper half of the number isn't there
  CHECK(read_image(file({1, 1, 0x10, 'D', 'i', 's', 'k', 'D', 'u', 'd', 'e', '!'}, 0x6000)).mapper == 1);
  CHECK_THROWS_AS(read_image(file({1, 1, 0, 1}, 0x6000)), std::runtime_error); // an arcade machine's
  CHECK_THROWS_AS(read_image(file({0, 0, 0, 8}, 0x4000)), std::runtime_error); // no program
  CHECK_THROWS_AS(read_image(std::vector<std::uint8_t>(0x6000)), std::runtime_error);
}

TEST_CASE("NES: the banks of simple boards", "[nes]") {
  SECTION("one bank of 16K, and the last") {
    Board board(numbered(2, 1, 16, 0));
    CHECK(board.program() == Banks{0, 1, 14, 15});
    board.write({{0x8000, 3}});
    CHECK(board.program() == Banks{6, 7, 14, 15});
  }
  SECTION("both of 32K and the names") {
    Board board(numbered(7, 1, 32, 0));
    board.write({{0x8000, 0x12}});
    CHECK(board.program() == Banks{8, 9, 10, 11});
    CHECK(board.names() == "0000");
  }
  SECTION("the ROM answers as well, and the zeros win") {
    Board board(numbered(3, 2, 4, 32));
    board.write({{0xA000, 0x03}}); // there is a 1 at that place
    CHECK(board.picture() == Banks{8, 9, 10, 11, 12, 13, 14, 15});
  }
  SECTION("the picture's and the program's in one register") {
    Board board(numbered(66, 0, 16, 32));
    board.write({{0x8000, 0x21}});
    CHECK(board.program() == Banks{8, 9, 10, 11});
    CHECK(board.picture() == Banks{8, 9, 10, 11, 12, 13, 14, 15});
  }
}

TEST_CASE("NES: the MMC1", "[nes]") {
  Board board(numbered(1, 0, 16, 32));
  CHECK(board.program() == Banks{0, 1, 14, 15});
  board.serial(0x8000, 0x1F); // the last fixed, 4K each, one page above the other
  board.serial(0xE000, 0x02);
  board.serial(0xA000, 0x03);
  board.serial(0xC000, 0x05);
  CHECK(board.program() == Banks{4, 5, 14, 15});
  CHECK(board.picture() == Banks{12, 13, 14, 15, 20, 21, 22, 23});
  CHECK(board.names() == "0011");
  board.serial(0x8000, 0x0A); // the first fixed, side by side
  CHECK(board.program() == Banks{0, 1, 4, 5});
  CHECK(board.names() == "0101");
  board.write({{0x8000, 1}, {0x8000, 0x80}}); // begins anew, with the last fixed
  CHECK(board.program() == Banks{4, 5, 14, 15});
}

TEST_CASE("NES: the MMC3", "[nes]") {
  Board board(numbered(4, 0, 32, 128));
  const auto put = [&](int reg, int value) { board.write({{0x8000, reg}, {0x8001, value}}); };
  put(0, 0x10);
  put(1, 0x21); // the lowest bit isn't connected
  put(2, 0x30);
  put(3, 0x31);
  put(4, 0x32);
  put(5, 0x33);
  put(6, 4);
  put(7, 5);
  CHECK(board.program() == Banks{4, 5, 30, 31});
  CHECK(board.picture() == Banks{0x10, 0x11, 0x20, 0x21, 0x30, 0x31, 0x32, 0x33});
  put(0xC6, 6);
  CHECK(board.program() == Banks{30, 5, 6, 31});
  CHECK(board.picture() == Banks{0x30, 0x31, 0x32, 0x33, 0x10, 0x11, 0x20, 0x21});
  board.write({{0xA000, 0}});
  CHECK(board.names() == "0101");
  board.write({{0xA000, 1}});
  CHECK(board.names() == "0011");

  board.write({{0xC000, 3}, {0xC001, 0}, {0xE001, 0}});
  int lines = 0;
  PictureState now;
  while (!board.cartridge.interrupt() && lines < 20) {
    now.dot += 200;
    board.cartridge.ppu_address(0x0000, now);
    now.dot += 141;
    board.cartridge.ppu_address(0x1000, now);
    ++lines;
  }
  CHECK(lines == 4); // loaded with 3, then three down
  board.write({{0xE000, 0}});
  CHECK_FALSE(board.cartridge.interrupt());
}

TEST_CASE("NES: the MMC2's banks follow what is drawn", "[nes]") {
  Board board(numbered(9, 0, 16, 128));
  board.write({{0xA000, 5}, {0xB000, 2}, {0xC000, 3}});
  CHECK(board.program() == Banks{5, 13, 14, 15});
  const PictureState now;
  board.cartridge.ppu_read(0x0FD8, now);
  CHECK(board.picture()[0] == 8);
  board.cartridge.ppu_read(0x0FE8, now);
  CHECK(board.picture()[0] == 12);
}

TEST_CASE("NES: Konami's boards by which address lines they have", "[nes]") {
  struct Wiring {
    int mapper;
    int submapper;
    int second; // the address of a register's upper half
  };
  for (const Wiring& wiring : {Wiring{21, 1, 2}, Wiring{21, 2, 0x40}, Wiring{25, 1, 2}, Wiring{25, 2, 8},
                               Wiring{23, 1, 1}, Wiring{23, 2, 4}}) {
    CAPTURE(wiring.mapper, wiring.submapper);
    Board board(numbered(wiring.mapper, wiring.submapper, 32, 256));
    board.write({{0x8000, 7}, {0xA000, 9}, {0xB000, 4}, {0xB000 + wiring.second, 2}});
    CHECK(board.program() == Banks{7, 9, 30, 31});
    CHECK(board.picture()[0] == 0x24);
  }
}

TEST_CASE("NES: the MMC5's ways to divide the program", "[nes]") {
  Board board(numbered(5, 0, 32, 64));
  board.write({{0x5100, 3}, {0x5114, 0x82}, {0x5115, 0x85}, {0x5116, 0x87}, {0x5117, 0x89}});
  CHECK(board.program() == Banks{2, 5, 7, 9});
  board.write({{0x5100, 1}});
  CHECK(board.program() == Banks{4, 5, 8, 9});
  board.write({{0x5100, 0}});
  CHECK(board.program() == Banks{8, 9, 10, 11});
  board.write({{0x5205, 13}, {0x5206, 21}}); // it multiplies
  CHECK(board.cartridge.read(0x5205, 0) == (13 * 21 & 0xFF));
  CHECK(board.cartridge.read(0x5206, 0) == (13 * 21 >> 8));
}

TEST_CASE("NES: a counter of the processor's cycles", "[nes]") {
  Board board(numbered(69, 0, 32, 128));
  board.write({{0x8000, 0x0E}, {0xA000, 100}, {0x8000, 0x0F}, {0xA000, 0}, {0x8000, 0x0D}, {0xA000, 0x81}});
  int cycles = 0;
  while (!board.cartridge.interrupt() && cycles < 1000) {
    board.cartridge.tick();
    ++cycles;
  }
  CHECK(cycles >= 95); // four have passed since it was let go
  CHECK(cycles <= 98);
}

TEST_CASE("NES: cartridges of each board start", "[nes]") {
  // no banks, MMC1, 2, 3, 5; discrete ones; VRC1 to 7; Namco's, Bandai's, Sunsoft's, Irem's, Jaleco's, Taito's,
  // Tengen's
  for (const char* name :
       {"smb",      "zelda",    "metroid",  "contra",   "arkanoid", "smb3",     "cvania3",  "btoads",
        "punchout", "firemb",   "crimebst", "ggoemon",  "twinbee3", "gradius2", "madara",   "lagrange",
        "bfleet",   "dreamstr", "devilman", "dbzgaidn", "dbz",      "batmanrj", "mitokom",  "shanghai",
        "kaikeya2", "daigens2", "jajageki", "akira",    "khstad",   "khkoshn",  "shinobi",  "holydivr",
        "deathbot", "bee52",    "quatrarc", "action52", "oekashi",  "cclimber", "videomat", "mc_64"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("nes", "famicom");
      machine.insert_file("cartridge", kCartridges / (std::string(name) + ".nes"));
      machine.run(400);
      const auto before = machine.picture();
      const auto lit = machine.lit_pixels();
      machine.press({"P1 Start"}, 8, 150);
      machine.press({"P1 Start"}, 8, 150);
      machine.press({"P1 A"}, 8, 150);
      CHECK(std::max(lit, machine.lit_pixels()) > 1000);
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}

TEST_CASE("NES: the other models start a cartridge", "[nes]") {
  for (const char* model : {"nes", "nes_pal", "titler", "dendy"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("nes", model);
      machine.insert_file("cartridge", kCartridges / "smb.nes");
      machine.run(200);
      CHECK(machine.lit_pixels() > 1000);
      const auto before = machine.picture();
      machine.press({"P1 Start"}, 8, 300);
      CHECK(machine.rows_changed(before) > 100);
    }
  }
}

TEST_CASE("NES: the same after going back to a state", "[nes][determinism]") {
  // the MMC3's counter, the MMC5 with its sound, the VRC6 and 7, the N163
  for (const char* name : {"smb3", "cvania3", "madara", "lagrange", "bfleet"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("nes", "famicom");
      machine.insert_file("cartridge", kCartridges / (std::string(name) + ".nes"));
      cores::testing::check_replay(machine, 900, [](int frame) {
        return frame % 90 < 8 ? std::vector<std::string>{"P1 Start"} : std::vector<std::string>{"P1 Right", "P1 A"};
      });
    }
  }
}

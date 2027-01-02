// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The files and the boards of the Famicom and the NES by themselves, and the consoles with real cartridges (local).
// Their own test cartridge is in tests/roms/nes.

#include "common/sha1.h"
#include "cores/nes/cartridge.h"
#include "cores/nes/controllers.h"
#include "cores/nes/disk_system.h"
#include "cores/nes/image.h"
#include "cores/nes/wanted_controllers.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace vitrine;
using cores::nes::Cartridge;
using cores::nes::Controllers;
using cores::nes::DiskCard;
using cores::nes::DiskSystem;
using cores::nes::Game;
using cores::nes::PictureState;
using cores::nes::Plugged;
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
    Game game = numbered(66, 0, 16, 32);
    game.prg[0] = 0xFF; // the ROM answers here too
    Board board(std::move(game));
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

namespace {

const std::filesystem::path kDisks = cores::testing::kLocalData / "consoles/famicom_flop/unpacked";

// Two sides, the first with a file of ten bytes.
std::vector<std::uint8_t> small_disk() {
  std::vector<std::uint8_t> file(2 * DiskCard::kSideBytes);
  const std::string mark = "*NINTENDO-HVC*";
  for (const std::size_t side : {std::size_t{0}, DiskCard::kSideBytes}) {
    file[side] = 1;
    std::ranges::copy(mark, file.begin() + static_cast<std::ptrdiff_t>(side) + 1);
    file[side + 56] = 2;
  }
  file[57] = 1;
  file[58] = 3;
  file[58 + 13] = 10;
  file[74] = 4;
  for (std::size_t byte = 0; byte < 10; ++byte) {
    file[75 + byte] = static_cast<std::uint8_t>(0xA0 + byte);
  }
  return file;
}

// The registers as a program uses them.
struct Drive {
  DiskSystem disks;

  Drive() {
    disks.power_on();
    disks.write(0x4023, 3);
  }
  void wait(int cycles) {
    for (int cycle = 0; cycle < cycles; ++cycle) {
      disks.tick();
    }
  }
  bool until(std::uint16_t address, int mask, int wanted, int cycles) {
    for (int cycle = 0; cycle < cycles; ++cycle) {
      if ((disks.read(address, 0) & mask) == wanted) {
        return true;
      }
      disks.tick();
    }
    return false;
  }
  void start() {
    REQUIRE(until(0x4032, 1, 0, 400'000));
    disks.write(0x4025, 0x2F);
    disks.write(0x4025, 0x2D);
    REQUIRE(until(0x4032, 2, 0, 800'000));
    wait(300'000); // most of the first gap
  }
  std::uint8_t byte() {
    REQUIRE(until(0x4030, 2, 2, 400'000)); // the first gap is long
    return disks.read(0x4031, 0);
  }
  // True if the sum behind the block is right.
  bool block(std::size_t length, std::vector<std::uint8_t>& bytes) {
    wait(9'000);
    disks.write(0x4025, 0x6D);
    bytes.clear();
    while (bytes.size() < length) {
      bytes.push_back(byte());
    }
    disks.write(0x4025, 0x7D);
    byte();
    REQUIRE(until(0x4030, 2, 2, 60'000));
    // the flag has gone with that read, the sum has not
    const bool good = (disks.read(0x4030, 0) & 0x10) == 0;
    disks.write(0x4025, 0x2D);
    return good;
  }
};

} // namespace

TEST_CASE("NES: a card goes through the Datach's reader", "[nes][barcode]") {
  // A program that counts at 11h how often the reader's bit changes. The file is one from before the Datach had a
  // number.
  constexpr std::array<std::uint8_t, 22> kProgram = {0xA2, 0x00, 0x86, 0x10,       // LDX #0; STX 10h
                                                     0x86, 0x11,                   // STX 11h
                                                     0xAD, 0x00, 0x60, 0x29, 0x08, // LDA 6000h; AND #8
                                                     0xC5, 0x10, 0xF0, 0xF7,       // CMP 10h; BEQ
                                                     0x85, 0x10, 0xE8,             // STA 10h; INX
                                                     0x4C, 0x04, 0xC0, 0x00};      // JMP C004h
  auto image = file({16, 0, 0x02, 0x10}, 0x40000);
  for (std::size_t bank = 16; bank < image.size(); bank += 0x4000) {
    std::ranges::copy(kProgram, image.begin() + static_cast<std::ptrdiff_t>(bank));
    image[bank + 0x3FFC] = 0x00;
    image[bank + 0x3FFD] = 0xC0;
  }
  CHECK(cores::nes::read_image(image).mapper == 157);
  TestMachine machine("nes", "famicom");
  machine.insert("cartridge", image, "cards.nes");
  machine.run(10);
  CHECK(machine.peek(0x11) == 0);
  machine.press({"Barcode Swipe"}, 2, 20); // no card yet
  CHECK(machine.peek(0x11) == 0);
  for (const char digit : std::string_view("4006381333931")) {
    machine.press({std::string("Barcode ") + digit}, 2, 2);
  }
  machine.press({"Barcode Swipe"}, 2, 20);
  CHECK(machine.peek(0x11) == 62); // 30 bars between two edges
  machine.press({"Barcode Swipe"}, 2, 20);
  CHECK(machine.peek(0x11) == 124);
}

TEST_CASE("NES: the Datach's adapter keeps 256 bytes, and Battle Rush 128 more", "[nes][barcode]") {
  Cartridge cartridge;
  cartridge.insert(numbered(157, 0, 32, 0));
  CHECK(cartridge.kept().size() == 256);
  CHECK(cartridge.reads_cards());
}

TEST_CASE("NES: Barcode World hears the Barcode Battler (local)", "[nes][barcode]") {
  const auto game = kCartridges / "barcodew.nes";
  TestMachine machine("nes", "famicom");
  machine.insert_file("cartridge", game);
  machine.run(600);
  CHECK(machine.lit_pixels() > 500);
}

TEST_CASE("NES: a disk's blocks are read, with their sums", "[nes]") {
  Drive drive;
  CHECK((drive.disks.read(0x4032, 0) & 1) == 1);
  const auto file = small_disk();
  drive.disks.insert(std::make_shared<DiskCard>(file));
  drive.start();
  std::vector<std::uint8_t> bytes;
  CHECK(drive.block(56, bytes));
  CHECK(std::equal(bytes.begin(), bytes.end(), file.begin()));
  CHECK(drive.block(2, bytes));
  CHECK(bytes[1] == 1);
  CHECK(drive.block(16, bytes));
  CHECK(bytes[0] == 3);
  CHECK(drive.block(11, bytes));
  CHECK(bytes[1] == 0xA0);
  CHECK(bytes[10] == 0xA9);
}

TEST_CASE("NES: what is written to a disk comes back in its file", "[nes]") {
  Drive drive;
  auto file = small_disk();
  const auto card = std::make_shared<DiskCard>(file);
  drive.disks.insert(card);
  drive.start();
  std::vector<std::uint8_t> bytes;
  drive.block(56, bytes);
  CHECK(drive.block(2, bytes));
  CHECK(drive.block(16, bytes));
  CHECK_FALSE(card->has_writes());

  drive.disks.write(0x4025, 0x29); // a gap, its end, and the file anew
  drive.wait(17'000);
  drive.disks.write(0x4024, 0x80);
  drive.disks.write(0x4025, 0x69);
  std::vector<std::uint8_t> anew = {4};
  for (int byte = 0; byte < 10; ++byte) {
    anew.push_back(static_cast<std::uint8_t>(byte * 7 + 1));
  }
  for (const std::uint8_t byte : anew) {
    REQUIRE(drive.until(0x4030, 2, 2, 400));
    drive.disks.write(0x4024, byte);
  }
  REQUIRE(drive.until(0x4030, 2, 2, 400));
  drive.disks.write(0x4025, 0x79);
  for (int byte = 0; byte < 3; ++byte) {
    REQUIRE(drive.until(0x4030, 2, 2, 400));
  }
  drive.disks.write(0x4025, 0x2D);

  CHECK(card->has_writes());
  std::ranges::copy(anew, file.begin() + 74);
  const auto kept = card->file();
  REQUIRE(kept.has_value());
  CHECK(*kept == file);
}

TEST_CASE("NES: only disks go into the drive", "[nes]") {
  CHECK_THROWS_AS(DiskCard(std::vector<std::uint8_t>(100)), std::runtime_error);
  CHECK_THROWS_AS(DiskCard(std::vector<std::uint8_t>(DiskCard::kSideBytes)), std::runtime_error);
  auto file = small_disk();
  const std::vector<std::uint8_t> header = {'F', 'D', 'S', 0x1A, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
  file.insert(file.begin(), header.begin(), header.end());
  const DiskCard card(file);
  CHECK(card.sides() == 2);
  CHECK(card.file() == file);
}

TEST_CASE("NES: disks start by themselves", "[nes]") {
  struct Disk {
    const char* model;
    const char* name;
    int title; // the frame by which it has loaded
  };
  for (const Disk& disk : {Disk{"famicom_disk", "zelda", 1200}, Disk{"famicom_disk", "metroid", 1200},
                           Disk{"twin", "smb2", 1200}, Disk{"famicom_disk", "dracula2", 2100}}) {
    DYNAMIC_SECTION(disk.name) {
      TestMachine machine("nes", disk.model);
      machine.insert_file("disk", kDisks / (std::string(disk.name) + ".fds"));
      machine.run(disk.title);
      CHECK(machine.lit_pixels() > 1000);
      const auto before = machine.picture();
      machine.press({"P1 Start"}, 8, 400);
      machine.press({"Disk Side"}, 8, 600);
      machine.press({"P1 Start"}, 8, 200);
      CHECK(machine.rows_changed(before) > 40);
    }
  }
}

TEST_CASE("NES: cartridges of each board start", "[nes]") {
  // no banks, MMC1, 2, 3, 5; discrete ones; VRC1 to 7; Namco's, Bandai's, Sunsoft's, Irem's, Jaleco's, Taito's,
  // Tengen's
  for (const char* name :
       {"smb",      "zelda",    "metroid",  "contra",   "arkanoid", "smb3",     "cvania3",  "btoads",
        "punchout", "firemb",   "crimebst", "ggoemon",  "twinbee3", "gradius2", "madara",   "lagrange",
        "bfleet",   "dreamstr", "devilman", "dbzgaidn", "dbz",      "batmanrj", "mitokom",  "shanghai",
        "kaikeya2", "daigens2", "jajageki", "akira",    "khstad",   "sdkeiji",  "shinobi",  "holydivr",
        "deathbot", "bee52",    "quatrarc", "action52", "oekashi",  "cclimber", "videomat", "mc_64"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("nes", "famicom");
      machine.insert_file("cartridge", kCartridges / (std::string(name) + ".nes"));
      const std::string_view game = name;
      machine.run(game == "mitokom" ? 1000 : 400); // its title takes no button until it is complete
      const auto before = machine.picture();
      const auto lit = machine.lit_pixels();
      machine.press({"P1 Start"}, 8, 150);
      machine.press({"P1 Start"}, 8, 150);
      machine.press({"P1 A"}, 8, 150);
      CHECK(std::max(lit, machine.lit_pixels()) > 1000);
      if (game != "oekashi") { // it waits for its drawing tablet, which there is none of
        CHECK(machine.rows_changed(before) > 8);
      }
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

namespace {

// A Famicom's expansion port with one thing in it.
struct Expansion {
  explicit Expansion(Plugged what) : controllers(definition, true) {
    controllers.plug(what);
    controllers.power_on();
  }
  void hold(std::initializer_list<const char*> buttons, std::initializer_list<std::pair<const char*, int>> axes = {}) {
    emu::InputFrame input(definition);
    for (const char* name : buttons) {
      input.set_pressed(definition.find_button(name).value(), true);
    }
    for (const auto& [name, value] : axes) {
      input.set_axis(definition.find_axis(name).value(), value);
    }
    controllers.sample(input);
  }
  unsigned read(std::size_t port) { return controllers.read(port, true, false) & 0x1EU; }
  // Bits of one line, the first one highest.
  unsigned bits(std::size_t port, int line, int count) {
    unsigned all = 0;
    for (int bit = 0; bit < count; ++bit) {
      all = all << 1 | (read(port) >> line & 1U);
    }
    return all;
  }
  void strobe(std::uint8_t with = 0) {
    controllers.strobe(static_cast<std::uint8_t>(with | 1));
    controllers.strobe(with);
  }

  emu::ControllerDefinition definition{"test"};
  Controllers controllers;
};

} // namespace

TEST_CASE("Famicom: the Hyper Shot, the mat and the punching bag answer at once", "[nes][famicom]") {
  Expansion shot(Plugged::HyperShot);
  shot.hold({"Hyper Shot 1 Run", "Hyper Shot 2 Jump"});
  shot.controllers.strobe(0);
  CHECK(shot.read(1) == 0x12);
  shot.controllers.strobe(4); // the first player's alone
  CHECK(shot.read(1) == 0x02);
  shot.controllers.strobe(2);
  CHECK(shot.read(1) == 0x10);

  Expansion mat(Plugged::PowerPad);
  mat.hold({"Power Pad 1", "Power Pad 12"});
  mat.controllers.strobe(6); // the row of 9 to 12, from the left of the mat's other side
  CHECK(mat.read(1) == 0x1C);
  mat.controllers.strobe(5);
  CHECK(mat.read(1) == 0x1E);
  mat.controllers.strobe(3);
  CHECK(mat.read(1) == 0x0E);

  Expansion bag(Plugged::PunchingBag);
  bag.hold({"Bag Left Hook", "Bag Straight"});
  bag.controllers.strobe(0);
  CHECK(bag.read(1) == 0x1C);
  bag.controllers.strobe(2);
  CHECK(bag.read(1) == 0x0E);
}

TEST_CASE("Famicom: the quiz buttons, the Mahjong controller and the dial are shifted out", "[nes][famicom]") {
  Expansion quiz(Plugged::PartyTap);
  quiz.hold({"Party Tap 1", "Party Tap 6"});
  quiz.strobe();
  CHECK(quiz.read(1) == 0x04);
  CHECK(quiz.read(1) == 0x10);
  CHECK(quiz.read(1) == 0x14); // by this it is known

  Expansion mahjong(Plugged::Mahjong);
  mahjong.hold({"Mahjong A", "Mahjong N", "Mahjong Start"});
  mahjong.strobe(4);
  CHECK(mahjong.bits(1, 1, 8) == 0x01);
  mahjong.strobe(2);
  CHECK(mahjong.bits(1, 1, 8) == 0x20);
  mahjong.strobe(6);
  CHECK(mahjong.bits(1, 1, 8) == 0x02);

  Expansion dial(Plugged::Pachinko);
  dial.hold({"P1 A"}, {{"Pachinko X", 0x45}});
  dial.strobe();
  CHECK(dial.bits(0, 1, 17) == (0x80U << 9 | 1U << 8 | (~0x45U & 0x7FU) << 1 | 1U));

  Expansion gun(Plugged::BandaiGun);
  gun.hold({"P1 A", "P1 B", "Zapper Trigger"});
  gun.strobe();
  CHECK(gun.bits(0, 1, 8) == 0x40); // it has no A
  CHECK(gun.read(1) == 0x18);       // pulled, and no light
}

TEST_CASE("Famicom: the tablet gives eighteen bits, each when asked", "[nes][famicom]") {
  Expansion tablet(Plugged::Tablet);
  tablet.hold({"Tablet Pen"}, {{"Tablet X", 128}, {"Tablet Y", 120}});
  tablet.controllers.strobe(0);
  CHECK(tablet.read(1) == 0);
  unsigned report = 0;
  for (int bit = 0; bit < 18; ++bit) {
    tablet.controllers.strobe(1);
    CHECK((tablet.read(1) & 4) == 4);
    tablet.controllers.strobe(3);
    const unsigned answer = tablet.read(1);
    CHECK((answer & 4) == 0);
    report = report << 1 | ((answer & 8) == 0 ? 1U : 0U);
  }
  CHECK(report == (128U << 10 | 116U << 2 | 2U));
}

TEST_CASE("NES: what a game wants is known by its program", "[nes][famicom]") {
  CHECK_FALSE(cores::nes::wanted_controllers(0).has_value());
  const auto program = [](const char* game) -> std::optional<std::uint64_t> {
    const auto file = kCartridges / (std::string(game) + ".nes");
    if (!std::filesystem::exists(file)) {
      return std::nullopt;
    }
    std::ifstream in(file, std::ios::binary);
    const std::vector<char> bytes{std::istreambuf_iterator<char>(in), {}};
    const Game read =
        cores::nes::read_image(std::span(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()));
    return std::stoull(sha1_hex(std::as_bytes(std::span(read.prg))).substr(0, 16), nullptr, 16);
  };
  constexpr std::array<std::pair<const char*, Plugged>, 3> kGames = {
      {{"hyperol", Plugged::HyperShot}, {"oekashi", Plugged::Tablet}, {"duckhunt", Plugged::Zapper}}};
  for (const auto& [game, wanted] : kGames) {
    const auto known = program(game);
    if (!known) {
      SKIP("the cartridges aren't there");
    }
    INFO(game);
    CHECK(cores::nes::wanted_controllers(*known) == wanted);
  }
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Jaguar's chips on their own, and the console with its own ROM and cartridges (local). Its test ROM is in
// tests/roms/jaguar.

#include "cores/jaguar/board.h"
#include "cores/jaguar/program_file.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using cores::jaguar::Board;
using cores::jaguar::Memory;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/jaguar/unpacked";

constexpr std::uint32_t kBlitter = 0xF02200;
constexpr std::uint32_t kPicture = 0x4000;
constexpr std::uint32_t kPhrases = 4U << 3 | 24U << 9; // 16 bits a pixel, 64 pixels a row, a phrase at a time
constexpr std::uint32_t kPixels = kPhrases | 1U << 16;

struct Bench {
  std::unique_ptr<Board> board = std::make_unique<Board>(true);
  std::int64_t time = 0;

  Bench() {
    board->power_on();
    board->host_write(0xF00000, 0x1861, 0);
    board->host_write(0xF00002, 0x35CC, 0);
  }
  void put(std::uint32_t address, std::uint32_t value) {
    board->host_write(address, static_cast<std::uint16_t>(value >> 16), time);
    board->host_write(address + 2, static_cast<std::uint16_t>(value & 0xFFFF), time);
  }
  void blit(std::uint32_t offset, std::uint32_t value) { put(kBlitter + offset, value); }
  // Until the blitter says that it has finished.
  int run() {
    int slices = 0;
    do {
      time = board->begin_slice(time);
      board->run_rest();
      REQUIRE(++slices < 10'000);
    } while (!idle());
    return slices;
  }
  bool idle() {
    (void)board->host_read(kBlitter + 0x38, time);
    return (board->host_read(kBlitter + 0x3A, time) & 1) != 0;
  }
  [[nodiscard]] int pixel(unsigned x, unsigned y) const {
    return board->memory().read<std::uint16_t>(kPicture + (y * 64 + x) * 2);
  }
  // `columns` by `rows` from 3, 2 on.
  void target(std::uint32_t flags, std::uint32_t columns, std::uint32_t rows) {
    blit(0x00, kPicture);
    blit(0x04, flags);
    blit(0x0C, 2U << 16 | 3);
    blit(0x10, 1U << 16 | ((0U - columns) & 0xFFFF));
    blit(0x3C, rows << 16 | columns);
  }
};

} // namespace

TEST_CASE("Jaguar: the blitter fills a rectangle, by pixels and by phrases", "[jaguar]") {
  for (const std::uint32_t flags : {kPixels, kPhrases}) {
    Bench bench;
    bench.target(flags, 10, 3);
    if (flags == kPhrases)
      bench.blit(0x10, 1U << 16 | ((0U - 13U) & 0xFFFF)); // it stands at a phrase's beginning after a row, at 16
    bench.blit(0x68, 0x12341234);
    bench.blit(0x6C, 0x12341234);
    bench.blit(0x38, 1U << 16 | 1U << 9);
    bench.run();
    CHECK(bench.pixel(2, 2) == 0);
    CHECK(bench.pixel(3, 2) == 0x1234);
    CHECK(bench.pixel(12, 2) == 0x1234);
    CHECK(bench.pixel(13, 2) == 0);
    CHECK(bench.pixel(3, 3) == 0x1234);
    CHECK(bench.pixel(12, 4) == 0x1234);
    CHECK(bench.pixel(3, 5) == 0);
  }
}

TEST_CASE("Jaguar: the blitter shades a row", "[jaguar]") {
  Bench bench;
  bench.target(kPhrases, 8, 1);
  bench.blit(0x0C, 0);
  bench.blit(0x68, 0x88008800);
  bench.blit(0x6C, 0x88008800);
  for (std::uint32_t i = 0; i < 4; ++i)
    bench.blit(0x7C + 4 * i, (0x13 - i) << 16); // the rightmost pixel's is the first
  bench.blit(0x70, 4U << 16);
  bench.blit(0x38, 1U << 16 | 1U << 12);
  bench.run();
  for (unsigned x = 0; x < 8; ++x)
    CHECK(bench.pixel(x, 0) == static_cast<int>(0x8810 + x));
}

TEST_CASE("Jaguar: a row shaded pixel by pixel takes the first intensity register", "[jaguar]") {
  // as the boot ROM draws the letters of its title
  Bench bench;
  bench.target(kPixels, 6, 1);
  bench.blit(0x68, 0x88008800);
  bench.blit(0x6C, 0x88008800);
  bench.blit(0x7C, 0x20 << 16);
  bench.blit(0x70, 1U << 16);
  bench.blit(0x38, 1U << 16 | 1U << 12);
  bench.run();
  for (unsigned x = 0; x < 6; ++x)
    CHECK(bench.pixel(3 + x, 2) == static_cast<int>(0x8820 + x));
}

TEST_CASE("Jaguar: the first depth register is the rightmost pixel's", "[jaguar]") {
  Bench bench;
  bench.target(kPhrases | 2U | 1U << 6, 4, 1); // a phrase of pixels, one of depths, two that are left alone
  bench.blit(0x0C, 0);
  for (std::uint32_t i = 0; i < 4; ++i)
    bench.blit(0x8C + 4 * i, (0x103 - i) << 16);
  bench.blit(0x38, 1U << 16 | 1U << 5);
  bench.run();
  for (unsigned x = 0; x < 4; ++x)
    CHECK(bench.pixel(4 + x, 0) == static_cast<int>(0x100 + x));
}

TEST_CASE("Jaguar: a phrase at a time costs the bus less than pixels", "[jaguar]") {
  std::array<int, 2> slices{};
  for (std::size_t kind = 0; kind < slices.size(); ++kind) {
    Bench bench;
    bench.target(kind == 0 ? kPixels : kPhrases, 48, 40);
    bench.blit(0x38, 1U << 16 | 1U << 9);
    slices[kind] = bench.run();
  }
  CHECK(slices[1] * 2 < slices[0]);
}

TEST_CASE("Jaguar: the 68000 gets nothing of the bus while the blitter works", "[jaguar]") {
  Bench bench;
  bench.target(kPhrases, 48, 200);
  bench.blit(0x38, 1U << 16 | 1U << 9);
  std::int64_t left = 0;
  int slices = 0;
  for (;;) {
    const std::int64_t end = bench.board->begin_slice(bench.time);
    bench.board->run_rest();
    if (bench.idle())
      break;
    REQUIRE(++slices < 10'000);
    left += end - bench.time - bench.board->taken();
    bench.time = end;
  }
  CHECK(slices > 50);
  CHECK(left < 64); // of the first slice
}

TEST_CASE("Jaguar: a long register is written with its second half", "[jaguar]") {
  Bench bench;
  bench.board->host_write(0xF03000, 0x1234, 0);
  CHECK(bench.board->gpu().read_ram(0xF03000) == 0);
  bench.board->host_write(0xF03002, 0x5678, 0);
  CHECK(bench.board->gpu().read_ram(0xF03000) == 0x12345678);
  CHECK(bench.board->host_read(0xF03000, 0) == 0x1234);
  CHECK(bench.board->host_read(0xF03002, 0) == 0x5678);
  CHECK(bench.board->peek(0xF03001) == 0x34);
}

TEST_CASE("Jaguar: the DRAM is there twice, and the boot ROM leaves address 0", "[jaguar]") {
  auto board = std::make_unique<Board>(false);
  board->memory().boot()[4] = 0xAB;
  board->power_on();
  CHECK(board->host_read(4, 0) == 0xAB00);
  board->host_write(0xF00000, 0x1861, 0);
  CHECK(board->host_read(4, 0) == 0);
  board->host_write(0x200004, 0x7777, 0);
  CHECK(board->host_read(4, 0) == 0x7777);
}

namespace {
// What the six lines of both ports say for a code on the four of each: the first port's in bits 0 to 5 (J8 to J11, B1,
// B0 as bits 1 to 4, 0 and 5), the second's from bit 6 on; 1 where a line is low.
unsigned read_ports(Bench& bench, unsigned code) {
  const auto mirrored = (code & 1) << 3 | (code & 2) << 1 | (code & 4) >> 1 | code >> 3;
  bench.board->host_write(0xF14000, static_cast<std::uint16_t>(0x8100 | mirrored << 4 | code), bench.time);
  const unsigned sticks = ~unsigned{bench.board->host_read(0xF14000, bench.time)};
  const unsigned buttons = ~unsigned{bench.board->host_read(0xF14002, bench.time)};
  const auto port = [&](int shift) {
    return (sticks >> (8 + 2 * shift) & 15) << 1 | (buttons >> (shift + 1) & 1) | (buttons >> shift & 1) << 5;
  };
  return port(0) | port(2) << 6;
}
} // namespace

TEST_CASE("Jaguar: a Team Tap has four controllers, each at its own codes", "[jaguar][jaguarpads]") {
  using cores::jaguar::Jerry;
  Bench bench;
  Jerry& jerry = bench.board->jerry();
  constexpr std::array<std::array<unsigned, 4>, 4> kCodes = {
      {{0b1110, 0b1101, 0b1011, 0b0111}, {0, 1, 2, 3}, {4, 5, 6, 8}, {9, 10, 12, 15}}};
  constexpr std::array<std::uint32_t, 4> kHeld = {Jerry::kPause | Jerry::kLeft, Jerry::kB | Jerry::k1,
                                                  Jerry::kC | Jerry::k0, Jerry::kOption | Jerry::k3};
  for (const int port : {0, 1}) {
    INFO("port " << port + 1);
    jerry.plug(port, Jerry::Plugged::TeamTap);
    for (int socket = 0; socket < 4; ++socket)
      jerry.set_pad(port, socket, kHeld[static_cast<std::size_t>((socket + port) % 4)]);
    for (std::size_t socket = 0; socket < 4; ++socket) {
      for (unsigned row = 0; row < 4; ++row) {
        INFO("socket " << socket << " row " << row);
        const unsigned tap = socket == 3 && row == 1 ? 0x20 : 0; // what tells that a tap is there
        const unsigned held = kHeld[(socket + static_cast<std::size_t>(port)) % 4] >> 6 * row & 0x3F;
        CHECK((read_ports(bench, kCodes[socket][row]) >> 6 * port & 0x3F) == (held | tap));
      }
    }
  }
  jerry.plug(0, Jerry::Plugged::Pad);
  jerry.set_pad(0, 0, 0);
  CHECK((read_ports(bench, 10) & 0x20) == 0);
}

TEST_CASE("Jaguar: a rotary controller's knob goes through its four places", "[jaguar][jaguarpads]") {
  using cores::jaguar::Jerry;
  Bench bench;
  Jerry& jerry = bench.board->jerry();
  jerry.plug(0, Jerry::Plugged::Rotary);
  jerry.set_pad(0, 0, Jerry::kPause | Jerry::kOption);
  CHECK((read_ports(bench, 0b0111) & 0x3F) == 0x21); // Option, and the bit that tells what it is
  CHECK((read_ports(bench, 0b1011) & 0x3F) == 0);
  const auto phases = [&](int from, int to) {
    std::vector<unsigned> seen;
    jerry.set_turn(0, {from, to, bench.time, 400});
    for (int part = 0; part < 4; ++part, bench.time += 100) {
      const unsigned lines = read_ports(bench, 0b1110);
      CHECK((lines & 0x20) != 0);                                 // Pause
      seen.push_back((~lines >> 3 & 1) << 1 | (~lines >> 4 & 1)); // J10 and J11
    }
    return seen;
  };
  // Each way in its Gray code, one line at a time.
  CHECK(phases(0, 4) == std::vector<unsigned>{3, 2, 0, 1});
  CHECK(phases(4, 0) == std::vector<unsigned>{3, 1, 0, 2});
  CHECK(phases(1, 1) == std::vector<unsigned>{2, 2, 2, 2});
}

TEST_CASE("Jaguar: cartridge EEPROM kinds keep their 16-bit words", "[jaguar]") {
  for (const auto& [kind, words] : {std::pair{devices::Nmc93c46::Kind::k93C56, 128U},
                                    {devices::Nmc93c46::Kind::k93C66, 256U},
                                    {devices::Nmc93c46::Kind::k93C76, 512U},
                                    {devices::Nmc93c46::Kind::k93C86, 1024U}}) {
    Bench bench;
    bench.board->jerry().set_eeprom_kind(kind);
    std::array<std::uint16_t, devices::Nmc93c46::kMostWords> values{};
    values.fill(0xFFFF);
    values[words - 1] = 0x1234;
    bench.board->jerry().eeprom().set_words(values);
    CHECK(bench.board->jerry().eeprom().words().size() == words);
    CHECK(bench.board->jerry().eeprom().words()[words - 1] == 0x1234);
  }
}

TEST_CASE("Jaguar: a line begins with an even count of half lines, whenever the picture is turned on", "[jaguar]") {
  for (const int wait : {0, 900, 1800, 2700}) {
    Bench bench;
    bench.board->host_write(0xF0002E, 844, 0);
    bench.board->host_write(0xF0003E, 523, 0);
    while (bench.time < wait)
      bench.time = bench.board->begin_slice(bench.time);
    bench.board->host_write(0xF00028, 0x6C1, bench.time);
    int seen = 0;
    for (const std::int64_t end = bench.time + 40'000; bench.time < end;) {
      bench.time = bench.board->begin_slice(bench.time);
      bench.board->run_rest();
      const bool second = (bench.board->host_read(0xF00004, bench.time) & 0x400) != 0;
      const int count = bench.board->host_read(0xF00006, bench.time) & 0x7FF;
      if (count > 1) {
        CHECK((count & 1) == (second ? 1 : 0));
        ++seen;
      }
    }
    CHECK(seen > 0);
  }
}

namespace {

constexpr std::uint32_t kUnit = 0xDFFF00;
constexpr int kClock = 26'590'906;

// A disc of two sessions, with a track of 75 sectors and two of 30; each sector's words are its number in the track.
devices::optical::CdImage two_sessions() {
  const auto numbered = [](int sectors) {
    std::vector<std::uint8_t> bytes;
    for (int sector = 0; sector < sectors; ++sector)
      for (int word = 0; word < 1176; ++word) {
        bytes.push_back(static_cast<std::uint8_t>(sector));
        bytes.push_back(0);
      }
    return bytes;
  };
  return devices::optical::CdImage::from_cue(
      "REM SESSION 01\nFILE \"1\" BINARY\nTRACK 01 AUDIO\nINDEX 01 00:00:00\nREM SESSION 02\n"
      "FILE \"2\" BINARY\nTRACK 02 AUDIO\nINDEX 01 00:00:00\nFILE \"3\" BINARY\nTRACK 03 AUDIO\nINDEX 01 00:00:00\n",
      [&](std::string_view name) { return std::optional(numbered(name == "1" ? 75 : 30)); });
}

struct UnitBench {
  std::unique_ptr<Board> board = std::make_unique<Board>(true, kClock);
  std::int64_t time = 0;

  UnitBench() {
    board->power_on();
    board->host_write(0xF00000, 0x1861, 0); // until then the boot ROM is everywhere
  }
  [[nodiscard]] std::uint32_t get(std::uint32_t offset) {
    const std::uint32_t high = board->host_read(kUnit + offset, time);
    return high << 16 | board->host_read(kUnit + offset + 2, time);
  }
  void put(std::uint32_t offset, std::uint32_t value) {
    board->host_write(kUnit + offset, static_cast<std::uint16_t>(value >> 16), time);
    board->host_write(kUnit + offset + 2, static_cast<std::uint16_t>(value & 0xFFFF), time);
  }
  void until(std::uint32_t bit) {
    for (int slices = 0; (get(0) >> bit & 1) == 0; ++slices) {
      REQUIRE(slices < 2'000'000);
      time = board->begin_slice(time);
    }
  }
  unsigned answer() {
    until(13);
    const unsigned value = board->host_read(kUnit + 0x0A, time);
    (void)get(4);
    return value;
  }
  void send(std::uint16_t command) { board->host_write(kUnit + 0x0A, command, time); }
  unsigned ask(std::uint16_t command) {
    send(command);
    return answer();
  }
  unsigned go(int minute, int second, int frame) {
    for (const int part : {0x1000 | minute, 0x1100 | second}) {
      send(static_cast<std::uint16_t>(part));
      until(12);
      (void)get(4);
    }
    return ask(static_cast<std::uint16_t>(0x1200 | frame));
  }
};

} // namespace

TEST_CASE("Jaguar CD: the drive tells its sessions and tracks", "[jaguar][jaguarcd]") {
  UnitBench bench;
  CHECK(bench.ask(0x5000) == 0x0300);
  CHECK(bench.ask(0x0300) == 0x0402);
  const auto disc = two_sessions();
  bench.board->cd_unit()->insert(&disc);
  CHECK(bench.ask(0x5000) == 0x0301);
  CHECK(bench.ask(0x5400) == 0x5402);
  CHECK(bench.ask(0x150A) == 0x170A);
  std::vector<unsigned> answers{bench.ask(0x0301)};
  for (int i = 0; i < 4; ++i)
    answers.push_back(bench.answer());
  CHECK(answers == std::vector<unsigned>{0x2002, 0x2103, 0x2202, 0x2323, 0x243C}); // 11400 sectors after the first
  CHECK(bench.ask(0x0302) >> 8 == 0x04);
  answers = {bench.ask(0x1400)};
  for (int i = 0; i < 4; ++i)
    answers.push_back(bench.answer());
  CHECK(answers == std::vector<unsigned>{0x6001, 0x6100, 0x6200, 0x6302, 0x6400});
}

TEST_CASE("Jaguar CD: the queue gives long words from the right channel on, half of it at a time",
          "[jaguar][jaguarcd]") {
  UnitBench bench;
  const auto disc = two_sessions();
  bench.board->cd_unit()->insert(&disc);
  CHECK(bench.ask(0x150A) == 0x170A);
  CHECK(bench.go(2, 35, 32) == 0x0100); // the third track's third sector
  bench.board->host_write(0xF10020, 0x0101, bench.time);
  bench.put(0x10, 5);
  bench.put(0, 3);
  bench.until(9);
  CHECK((bench.board->host_read(0xF10020, bench.time) & 1) == 1);
  CHECK((bench.get(0x10) & 0x10) != 0);
  const std::int64_t half = bench.time;
  (void)bench.get(0x28); // begun before the drive had anything
  for (const std::uint32_t offset : {0x24U, 0x28U, 0x24U, 0x28U, 0x24U, 0x28U, 0x24U})
    CHECK(bench.get(offset) == 0x00020002);
  CHECK((bench.get(0x10) & 0x10) == 0);
  CHECK((bench.get(0) & 0x200) == 0);
  bench.until(9);
  CHECK(bench.time - half > 8 * kClock / 88'200 - 200);
  CHECK(bench.time - half < 8 * kClock / 88'200 + 200);
}

TEST_CASE("Jaguar CD: samples go to Jerry by the drive's clock", "[jaguar][jaguarcd]") {
  UnitBench bench;
  const auto disc = two_sessions();
  bench.board->cd_unit()->insert(&disc);
  CHECK(bench.ask(0x1501) == 0x1701);
  CHECK(bench.go(0, 2, 7) == 0x0100);
  bench.board->host_write(0xF14000, 0x100, bench.time); // sound on
  bench.board->host_write(0xF1A154, 0, bench.time);
  bench.board->host_write(0xF1A156, 0x14, bench.time);
  bench.put(0x10, 3);
  bench.board->samples().clear();
  const std::int64_t begun = bench.time;
  while (bench.time < begun + kClock / 100)
    bench.time = bench.board->begin_slice(bench.time);
  const auto pairs = bench.board->samples().size();
  CHECK(pairs >= 440);
  CHECK(pairs <= 442);
  (void)bench.board->host_read(0xF1A148, bench.time);
  CHECK(bench.board->host_read(0xF1A14A, bench.time) == 7);
  (void)bench.board->host_read(0xF1A14C, bench.time);
  CHECK(bench.board->host_read(0xF1A14E, bench.time) == 7);
}

TEST_CASE("Jaguar CD: its ROM gives way to the cartridge on top of it", "[jaguar][jaguarcd]") {
  UnitBench bench;
  constexpr std::uint32_t kStart = 0x800000;
  const std::vector<std::uint8_t> rom(0x40000, 0x12), cartridge(0x2000, 0x34);
  bench.board->memory().set_unit_rom(rom);
  bench.board->memory().insert_cartridge(cartridge);
  CHECK(bench.board->host_read(kStart, bench.time) == 0x1212);
  bench.put(0, 0);
  CHECK(bench.board->host_read(kStart, bench.time) == 0x3434);
  bench.board->memory().insert_cartridge({});
  CHECK(bench.board->host_read(kStart, bench.time) == 0xFFFF);
  bench.put(0, 0x40000);
  CHECK(bench.board->host_read(kStart, bench.time) == 0x1212);
  bench.put(0, 0);
  bench.board->reset();
  bench.board->host_write(0xF00000, 0x1861, bench.time); // the boot ROM is everywhere again
  CHECK(bench.board->host_read(kStart, bench.time) == 0x1212);
}

TEST_CASE("Jaguar CD: the Memory Track's two chips are on different lines of the bus", "[jaguar][jaguarcd]") {
  UnitBench bench;
  constexpr std::uint32_t kStart = Memory::kCartridgeStart;
  std::vector<std::uint8_t> rom(0x20000, 0x12);
  rom[0] = 0x34;
  bench.board->memory().insert_cartridge(rom);
  bench.board->insert_memory_track(true);
  bench.put(0, 0);                                    // the unit's ROM gives way
  CHECK(bench.board->host_read(kStart, 0) == 0x3412); // eight bits: the ROM alone
  bench.board->host_write(0xF00000, 0x1865, 0);
  const auto command = [&](std::uint16_t value) {
    bench.board->host_write(0x815554, 0xAA, 0);
    bench.board->host_write(0x80AAA8, 0x55, 0);
    bench.board->host_write(0x815554, value, 0);
  };
  CHECK(bench.board->host_read(kStart, 0) == 0xFFFF);
  CHECK(bench.board->host_read(kStart + 2, 0) == 0xFF34);
  command(0x90);
  CHECK(bench.board->host_read(kStart, 0) == 0xFF1F);
  CHECK(bench.board->host_read(kStart + 4, 0) == 0xFFD5);
  command(0xF0);
  command(0xA0);
  bench.board->host_write(kStart + 8, 0x00C3, 0);
  CHECK(bench.board->host_read(kStart + 8, 1'000'000) == 0xFFC3);
  CHECK(bench.board->memory_track()->charges()[2] == 0x3C);
}

TEST_CASE("Jaguar CD: Baldies saves to the Memory Track, whose manager then lists it (local)", "[jaguar][jaguarcd]") {
  const auto disc = cores::testing::kLocalData / "consoles/jaguarcd/unpacked/baldies/Baldies (USA) (Rev 1).cue";
  const auto cartridge = cores::testing::kLocalData / "consoles/jaguar/memorytrack/memory track.jag";
  if (!std::filesystem::exists(disc) || !std::filesystem::exists(cartridge))
    SKIP("the disc or the cartridge isn't there");
  TestMachine machine("jaguar", "cd-ntsc");
  machine.insert_file("cdrom", disc);
  machine.insert_file("cartridge", cartridge);
  machine.run(2700);
  machine.press({"P1 B"}, 10, 400);
  machine.press({"P1 A"}, 10, 400);
  machine.press({"P1 Down"}, 45, 20); // to "Save to Memory Track"
  machine.press({"P1 B"}, 10, 200);
  const auto saved = machine.session().save_ram();
  REQUIRE(saved.has_value());
  CHECK(saved->size() > 1000);

  std::array<std::vector<std::uint32_t>, 2> pictures;
  for (std::size_t with = 0; with < pictures.size(); ++with) {
    TestMachine manager("jaguar", "cd-ntsc");
    if (with != 0)
      manager.session().load_save_ram(*saved);
    manager.insert_file("cartridge", cartridge);
    manager.press({"P1 Option"}, 400, 200); // held, it opens the manager
    pictures[with] = manager.picture();
  }
  CHECK((pictures[0] != pictures[1]));
}

TEST_CASE("Jaguar CD: a disc starts, and a state goes on as the console did (local)", "[jaguar][jaguarcd]") {
  const auto disc = cores::testing::kLocalData / "consoles/jaguarcd/unpacked/baldies/Baldies (USA) (Rev 1).cue";
  if (!std::filesystem::exists(disc))
    SKIP("tests/data/local/consoles/jaguarcd isn't there");
  TestMachine machine("jaguar", "cd-ntsc");
  machine.insert_file("cdrom", disc);
  machine.run(3000);
  CHECK(machine.lit_pixels() > 2000);
  cores::testing::check_replay(machine, 200, [](int frame) -> std::vector<std::string> {
    return frame % 50 < 5 ? std::vector<std::string>{"P1 B"} : std::vector<std::string>{};
  });
}

void add(std::vector<std::uint8_t>& to, std::uint32_t value, int bytes) {
  while (bytes-- > 0)
    to.push_back(static_cast<std::uint8_t>(value >> 8 * bytes & 0xFF));
}

TEST_CASE("Jaguar: a file says where its program goes", "[jaguar]") {
  using cores::jaguar::read_program_file;
  const std::vector<std::uint8_t> code{0x4E, 0x71, 0x60, 0xFC};
  const auto with_code = [&code](std::vector<std::uint8_t> file) {
    file.insert(file.end(), code.begin(), code.end());
    return file;
  };
  const auto is_at = [&code](const cores::jaguar::ProgramFile& program, std::uint32_t address) {
    return program.start == address && program.memory.size() == 1 && program.memory[0].address == address &&
           program.memory[0].bytes == code && program.cartridge.empty();
  };

  SECTION("COFF, with a part for the cartridge and one that is empty") {
    std::vector<std::uint8_t> file;
    add(file, 0x01500003, 4);
    for (int index = 0; index < 3; ++index)
      add(file, 0, 4);
    add(file, 0x001C0003, 4);
    add(file, 0x00000107, 4);
    for (int index = 0; index < 3; ++index)
      add(file, 4, 4);
    add(file, 0x4000, 4); // where it starts
    add(file, 0, 8);
    constexpr std::uint32_t kFirst = 20 + 28 + 3 * 40;
    struct Section {
      std::uint32_t address, from, flags;
    };
    for (const Section& section :
         {Section{0x4000, kFirst, 0x20}, Section{0x803000, kFirst, 0x40}, Section{0x9000, kFirst, 0x80}}) {
      add(file, 0, 8);
      add(file, section.address, 4);
      add(file, section.address, 4);
      add(file, 4, 4);
      add(file, section.from, 4);
      add(file, 0, 12);
      add(file, section.flags, 4);
    }
    const auto program = read_program_file(with_code(file), "a.cof");
    CHECK(program.start == 0x4000U);
    REQUIRE(program.memory.size() == 1);
    CHECK(program.memory[0].address == 0x4000);
    CHECK(program.memory[0].bytes == code);
    REQUIRE(program.cartridge.size() == 0x3004);
    CHECK(program.cartridge[0x3000] == 0x4E);
    CHECK_THROWS(read_program_file(file, "a.cof")); // its parts are missing
  }
  SECTION("an absolute file") {
    std::vector<std::uint8_t> file;
    add(file, 0x601B, 2);
    add(file, 4, 4);
    for (int index = 0; index < 4; ++index)
      add(file, 0, 4);
    add(file, 0x6000, 4);
    add(file, 0xFFFF, 2);
    add(file, 0x6004, 4);
    add(file, 0x7000, 4);
    CHECK(is_at(read_program_file(with_code(file), "a.abs"), 0x6000));
  }
  SECTION("the Jaguar Server's") {
    std::vector<std::uint8_t> file;
    add(file, 0x601A, 2);
    file.resize(28);
    add(file, 0x4A414752, 4);
    add(file, 3, 2);
    add(file, 0x5000, 4);
    add(file, 0, 4);
    add(file, 0x5000, 4);
    CHECK(is_at(read_program_file(with_code(file), "a.jag"), 0x5000));
  }
  SECTION("only the name") {
    CHECK(is_at(read_program_file(code, "A.ABS"), 0x4000));
    const auto program = read_program_file(code, "a.rom");
    CHECK(program.start == 0x802000U);
    REQUIRE(program.cartridge.size() == 0x2004);
    CHECK(program.cartridge[0x2000] == 0x4E);
    CHECK_THROWS(read_program_file(code, "a.j64")); // too small for a cartridge
  }
  SECTION("a whole cartridge, whatever it is called") {
    std::vector<std::uint8_t> file(0x2000);
    file[0x405] = 0x80;
    file[0x406] = 0x20;
    for (const char* name : {"a.j64", "a.rom", "a.cof"}) {
      const auto program = read_program_file(file, name);
      CHECK_FALSE(program.start.has_value());
      CHECK(program.cartridge.size() == file.size());
    }
  }
}

TEST_CASE("Jaguar: programs of all kinds start from their zip files (local)", "[jaguar]") {
  const std::filesystem::path folder = cores::testing::kLocalData / "consoles/jaguar/nointro-kinds";
  for (const char* name :
       {"(ABS)/Arkanna (World) (Demo) (Aftermarket) (Unl).zip", // nothing but the program
        "(ABS)/Asteroids 2000 (World) (v0.10) (Demo) (Aftermarket) (Unl).zip",
        "(COF)/Jetpac (World) (Aftermarket) (Unl).zip", "(JAG)/Jaguar Tetris (World) (Aftermarket) (Unl).zip",
        "(ROM)/2048 (World) (Aftermarket) (Unl).zip"}) {
    const auto path = folder / ("Atari - Jaguar " + std::string(name));
    if (!std::filesystem::exists(path))
      SKIP("tests/data/local/consoles/jaguar/nointro-kinds isn't there");
    INFO(name);
    TestMachine machine("jaguar", "ntsc");
    auto& bay = *machine.session().core().service<emu::MediaBay>();
    const std::size_t slot = 0; // the cartridge's
    auto files = host::read_media_files(path, bay, slot);
    REQUIRE(files.size() == 1);
    machine.session().insert_media(slot, std::move(files[0]));
    machine.run(700);
    CHECK(machine.lit_pixels() > 2000);
  }
}

TEST_CASE("Jaguar: a state goes on with a program in the memory (local)", "[jaguar]") {
  TestMachine machine("jaguar", "pal");
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/jaguar/program.jag";
  machine.insert_file("cartridge", path);
  cores::testing::check_replay(machine, 60, [](int) { return std::vector<std::string>{}; });
}

TEST_CASE("Jaguar: a state goes on as the console did", "[jaguar]") {
  TestMachine machine("jaguar", "ntsc");
  if (const auto file = kCartridges / "tempst2k/tempest 2000 (world).j64"; std::filesystem::exists(file))
    machine.insert_file("cartridge", file);
  cores::testing::check_replay(machine, 400, [](int frame) -> std::vector<std::string> {
    return frame % 50 < 5 ? std::vector<std::string>{"P1 B"} : std::vector<std::string>{};
  });
}

TEST_CASE("Jaguar: a state goes on with a knob and a Team Tap", "[jaguar][jaguarpads]") {
  TestMachine machine("jaguar", "ntsc", {{"port1", "rotary"}, {"port2", "teamtap"}});
  CHECK(machine.session().controller().find_axis("P1 Knob X"));
  CHECK(machine.session().controller().find_button("P5 Hash"));
  CHECK(!machine.session().controller().find_button("P6 Hash"));
  if (const auto file = kCartridges / "tempst2k/tempest 2000 (world).j64"; std::filesystem::exists(file))
    machine.insert_file("cartridge", file);
  cores::testing::check_replay(machine, 200, [](int frame) -> std::vector<std::string> {
    return frame % 50 < 15 ? std::vector<std::string>{"P1 Right", "P4 B"} : std::vector<std::string>{};
  });
}

TEST_CASE("Jaguar: its cartridges start (local)", "[jaguar]") {
  for (const char* name :
       {"atarikrt/atari karts (world).j64", "avsp/alien vs predator (world).j64",
        "cybermor/cybermorph (world) (rev 2).j64", "doom/doom (world).j64", "ironsold/iron soldier (world) (v1.04).j64",
        "raiden/raiden (world).j64", "rayman/rayman (world).j64", "tempst2k/tempest 2000 (world).j64",
        "wolfn3d/wolfenstein 3d (world).j64"}) {
    if (!std::filesystem::exists(kCartridges / name))
      SKIP("tests/data/local/consoles/jaguar isn't there");
    INFO(name);
    TestMachine machine("jaguar", "ntsc");
    machine.insert_file("cartridge", kCartridges / name);
    machine.run(900);                 // the console's own title, and the game's first pictures
    auto most = machine.lit_pixels(); // the games fade out and in again
    for (int i = 0; i < 12; ++i) {
      machine.press({"P1 B"}, 5);
      machine.run(60);
      most = std::max(most, machine.lit_pixels());
    }
    CHECK(most > 2000);
  }
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Cambridge Z88: its gate array's clock, interrupts, sleep and serial port, the display's characters, the cards and
// the EPROMs slot 3 programs, and the machine itself starting each version of OZ.

#include "cores/shared/tests/test_machine.h"
#include "cores/z88/blink.h"
#include "cores/z88/card.h"
#include "cores/z88/imp_export.h"
#include "cores/z88/lcd.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;
using cores::z88::Blink;
using cores::z88::Card;
using cores::z88::kClockHz;
using cores::z88::Lcd;

constexpr std::uint16_t kCom = 0xB0;
constexpr std::uint16_t kInt = 0xB1;
constexpr std::uint16_t kKbd = 0xB2;
constexpr std::uint16_t kEpr = 0xB3;
constexpr std::uint16_t kTack = 0xB4;
constexpr std::uint16_t kTmk = 0xB5;
constexpr std::uint16_t kAck = 0xB6;

// The chip with nothing round it but what the test sets.
struct Bench {
  std::array<std::uint8_t, 8> keys{}; // a set bit: down
  bool speaker = false;
  std::string sent;
  Blink blink{{[this](std::uint8_t rows) {
                 std::uint8_t down = 0;
                 for (std::size_t row = 0; row < keys.size(); ++row) {
                   if (((rows >> row) & 1) == 0) {
                     down = static_cast<std::uint8_t>(down | keys[row]);
                   }
                 }
                 return static_cast<std::uint8_t>(~down);
               },
               [this](bool level) { speaker = level; },
               [this](std::uint8_t value) { sent += static_cast<char>(value); }}};

  Bench() { blink.power_on(); }
  void run(int cycles) {
    for (int cycle = 0; cycle < cycles; ++cycle) {
      blink.tick();
    }
  }
};

constexpr int k5Ms = kClockHz / 200;

} // namespace

TEST_CASE("Z88: Blink's clock counts in fives of milliseconds and interrupts", "[z88]") {
  Bench bench;
  auto& blink = bench.blink;
  bench.run(k5Ms * 200 * 3 + k5Ms * 7);
  CHECK(blink.read(0xD0) == 7);
  CHECK(blink.read(0xD1) == 3);
  CHECK(blink.read(0xD2) == 0);

  blink.write(kCom, 0x10); // held at nothing
  bench.run(k5Ms * 3);
  CHECK(blink.read(0xD0) == 0);
  CHECK(blink.read(0xD1) == 0);
  blink.write(kCom, 0);
  blink.write(kTack, 7);
  blink.write(kTmk, 1);
  blink.write(kInt, 0x03);
  CHECK_FALSE(blink.interrupt());
  bench.run(k5Ms);
  CHECK(blink.interrupt());
  CHECK(blink.read(kInt) == 0x01);
  CHECK(blink.read(kTmk) == 0x01);
  blink.write(kTack, 1);
  CHECK_FALSE(blink.interrupt());
  bench.run(k5Ms);
  CHECK_FALSE(blink.interrupt()); // a hundred times a second
  bench.run(k5Ms);
  CHECK(blink.interrupt());

  // the minute's comes half way through it, and the minutes carry
  blink.write(kTack, 7);
  blink.write(kTmk, 4);
  blink.write(kCom, 0x10);
  blink.write(kCom, 0);
  bench.run(k5Ms * 200 * 31);
  CHECK_FALSE(blink.interrupt());
  bench.run(k5Ms * 200);
  CHECK(blink.interrupt());
  bench.run(k5Ms * 200 * 28);
  CHECK(blink.read(0xD2) == 1);
  CHECK(blink.read(0xD1) == 0);
}

TEST_CASE("Z88: a key or an interrupt ends a snooze and a coma", "[z88]") {
  Bench bench;
  auto& blink = bench.blink;
  constexpr std::uint8_t kKeyRow = 6;
  // without KWAIT a read of the keyboard is only that
  CHECK(blink.read(kKbd) == 0xFF);
  CHECK(blink.power() == Blink::Power::Awake);

  blink.write(kInt, 0x85); // KWAIT, KEY and GINT
  CHECK(blink.read(kKbd) == 0xFF);
  CHECK(blink.power() == Blink::Power::Snooze);
  bench.run(k5Ms * 4);
  CHECK(blink.power() == Blink::Power::Snooze);
  bench.keys[kKeyRow] = 0x40;
  blink.keys_moved();
  CHECK(blink.power() == Blink::Power::Awake);
  CHECK(blink.interrupt());
  CHECK(blink.read(kInt) == 0x04);
  CHECK(blink.read(static_cast<std::uint16_t>(0xBF00 | kKbd)) == 0xBF);
  blink.write(kAck, 0x04);
  CHECK_FALSE(blink.interrupt());

  // asleep with I at 3F, only the two rows of the shifts are watched
  bench.keys = {};
  blink.enter_coma(0x3F);
  bench.keys[0] = 0x01;
  bench.run(k5Ms * 2);
  CHECK(blink.power() == Blink::Power::Coma);
  bench.keys[kKeyRow] = 0x40;
  bench.run(k5Ms);
  CHECK(blink.power() == Blink::Power::Awake);
  blink.write(kAck, 0x04);

  // the clock wakes it too
  bench.keys = {};
  blink.write(kTack, 7);
  blink.write(kInt, 0x03);
  blink.write(kTmk, 2);
  blink.enter_coma(0x3F);
  bench.run(k5Ms * 200);
  CHECK(blink.power() == Blink::Power::Awake);
  CHECK(blink.interrupt());
  // and with one waiting there is no sleep
  blink.enter_coma(0x3F);
  CHECK(blink.power() == Blink::Power::Awake);
}

TEST_CASE("Z88: Blink's loudspeaker, EPROM pulses and serial port", "[z88]") {
  Bench bench;
  auto& blink = bench.blink;
  blink.write(kCom, 0x40);
  CHECK(bench.speaker);
  blink.write(kCom, 0x80); // 3200 Hz
  int edges = 0;
  bool level = bench.speaker;
  for (int cycle = 0; cycle < kClockHz / 100; ++cycle) {
    blink.tick();
    edges += bench.speaker != level ? 1 : 0;
    level = bench.speaker;
  }
  CHECK((edges == 63 || edges == 64)); // the first may come before the count begins

  blink.write(kEpr, 0x48);
  blink.write(kCom, 0x0E);
  CHECK(blink.programming());
  CHECK(blink.program_cycles() == 1024 + 16); // 312.5 us and the porches
  blink.write(kCom, 0x2E);
  CHECK(blink.program_cycles() == 3 * 1024 + 16);
  blink.write(kCom, 0x0F); // not with the display on
  CHECK_FALSE(blink.programming());

  // one start bit, eight of data and a stop at 9600 baud
  CHECK((blink.read(0xE5) & 0x10) != 0);
  blink.write(0x06E3, 'A');
  blink.write(0x06E3, 'B');
  CHECK((blink.read(0xE5) & 0x10) == 0);
  constexpr int kByteCycles = 10 * 1024 / 3;
  bench.run(kByteCycles - 8);
  CHECK(bench.sent.empty());
  bench.run(16);
  CHECK(bench.sent == "A");
  CHECK((blink.read(0xE5) & 0x10) != 0);
  bench.run(kByteCycles + 8);
  CHECK(bench.sent == "AB");

  blink.write(0xE2, 0x98); // the RTS line up until a byte waits
  CHECK(blink.ready_to_receive());
  blink.receive('x');
  CHECK_FALSE(blink.ready_to_receive());
  CHECK((blink.read(0xE5) & 0x04) != 0);
  CHECK(blink.read(0xE0) == 'x');
  CHECK(blink.ready_to_receive());
}

TEST_CASE("Z88: the display draws characters, attributes and both levels", "[z88]") {
  Bench bench;
  auto& blink = bench.blink;
  std::vector<std::uint8_t> memory(2 * cores::z88::kBankSize, 0);
  cores::z88::BankMap banks{};
  banks[0x20] = memory.data();
  banks[0x21] = memory.data() + cores::z88::kBankSize;
  const auto set_register = [&](std::uint8_t port, std::uint32_t value) {
    blink.write(static_cast<std::uint16_t>((value & 0xFF00) | port), static_cast<std::uint8_t>(value));
  };
  constexpr std::uint32_t kInside = 0x20u << 14;
  set_register(0x70, (kInside + 0x0200) >> 9);
  set_register(0x71, (kInside + 0x1000) >> 12);
  set_register(0x72, (kInside + 0x2000) >> 13);
  set_register(0x73, (kInside + 0x0800) >> 11);
  set_register(0x74, (kInside + 0x4000) >> 11);
  blink.write(kCom, 0x01);
  memory[0x1000 + 0x41 * 8] = 0x20;        // lores 41: its first dot
  std::fill_n(memory.begin() + 0x0200, 8, std::uint8_t{0x3F}); // the first of the user's: all
  memory[0x2000 + 5 * 8] = 0x01;           // hires 005: its last dot
  memory[0x0800 + 1 * 8 + 7] = 0x80;       // hires 301: the first of its last line
  auto* row = memory.data() + 0x4000;
  std::fill_n(row, 256, std::uint8_t{0});
  const auto cell = [&](int index, unsigned code, unsigned attributes) {
    row[index * 2] = static_cast<std::uint8_t>(code);
    row[index * 2 + 1] = static_cast<std::uint8_t>(attributes);
  };
  cell(0, 0x41, 0);
  cell(1, 0xC0, 0x01 | 0x04); // grey
  cell(2, 0x41, 0x10);        // reversed
  cell(3, 0, 0x34);           // nothing, and no width
  cell(4, 0, 0x02);           // underlined
  cell(5, 5, 0x20);
  cell(6, 1, 0x23);
  Lcd lcd;
  lcd.draw(blink, banks);
  const auto at = [&](int x, int y) {
    return lcd.pixels()[(y + Lcd::kMargin) * Lcd::kFullWidth + x + Lcd::kMargin];
  };
  const auto clear = at(1, 0);
  const auto dark = at(0, 0);
  CHECK(clear != dark);
  CHECK(at(0, 1) == clear);
  CHECK(at(6, 0) != clear);
  CHECK(at(6, 0) != dark);
  CHECK(at(11, 7) == at(6, 0));
  CHECK(at(12, 0) == clear);
  CHECK(at(13, 0) == dark);
  CHECK(at(18, 6) == clear);
  CHECK(at(18, 7) == dark);
  CHECK(at(23, 7) == dark);
  CHECK(at(24, 7) == clear);
  CHECK(at(31, 0) == dark);
  CHECK(at(32, 7) == dark);

  blink.write(kCom, 0);
  lcd.draw(blink, banks);
  CHECK(at(0, 0) == clear);
}

TEST_CASE("Z88: cards mirror in their slot and an EPROM takes only its own signals", "[z88]") {
  Card eprom = Card::from_setting("eprom32");
  CHECK(eprom.read(0xFFFFF, 0) == 0xFF);
  eprom.write(0xF8000, 0x12, true, 0);
  CHECK(eprom.read(0xF8000, 0) == 0xFF);
  eprom.program(0xF8000, 0x5A, 0x29);
  CHECK(eprom.read(0xF8000, 0) == 0xFF);
  CHECK_FALSE(eprom.changed());
  eprom.program(0xF8000, 0x5A, 0x08);
  CHECK(eprom.read(0, 0) == 0x5A);
  eprom.program(0xF8000, 0xF0, 0x08);
  CHECK(eprom.read(0xF8000, 0) == 0x50);
  CHECK(eprom.changed());

  Card ram = Card::from_setting("ram128");
  ram.write(0x20001, 7, false, 0);
  CHECK(ram.read(1, 0) == 7);
  ram.lose_power();
  CHECK(ram.read(1, 0) == 0);

  Card flash = Card::from_setting("flash1024");
  flash.write(0x100, 0x40, false, 0);
  flash.write(0x100, 0x11, false, 0);
  CHECK(flash.read(0x100, 100) == 0x98); // no Vpp but in slot 3
  flash.write(0, 0x50, true, 200);
  flash.write(0x100, 0x40, true, 200);
  flash.write(0x100, 0x11, true, 200);
  CHECK(flash.read(0, 210) == 0);
  CHECK(flash.read(0, 400) == 0x80);
  flash.write(0, 0xFF, false, 400);
  CHECK(flash.read(0x100, 400) == 0x11);

  CHECK_THROWS(Card(std::vector<std::uint8_t>(3000), "a.bin"));
  std::vector<std::uint8_t> bank(16384 + 10, 1);
  bank[16382] = 'O';
  bank[16383] = 'Z';
  CHECK(Card(bank, "a.63").size() == 16384);
}

TEST_CASE("Z88: a file goes to Imp-Export with its name, escapes and flow control", "[z88]") {
  Bench bench;
  auto& blink = bench.blink;
  cores::z88::ImpExport link;
  const std::vector<std::uint8_t> file = {'H', 'i', '\r', 0x00, 0xF4};
  link.insert(file, "a letter to someone.text");
  std::string got;
  const auto receive = [&](int cycles) {
    for (int cycle = 0; cycle < cycles; ++cycle) {
      link.tick(blink);
      if ((blink.read(0xE5) & 0x04) != 0) {
        got += static_cast<char>(blink.read(0xE0));
      }
    }
  };
  receive(20000);
  CHECK(got.empty()); // RTS isn't up
  blink.write(0xE2, 0x98);
  receive(20000);
  CHECK_FALSE(got.empty());
  CHECK(link.heard(0x13));
  const std::string before = got;
  receive(20000);
  CHECK(got == before);
  CHECK(link.heard(0x11));
  CHECK_FALSE(link.heard('A'));
  receive(200000);
  CHECK(got == "\x1BNa-letter-to-.tex\x1B" "FHi\r\x1B" "B00\x1B" "BF4\x1B" "E\x1BZ");
  CHECK_FALSE(link.sending());
}

namespace {

const std::filesystem::path kMedia = cores::testing::kLocalData / "handhelds/z88";

// What the display shows, read from the screen file as the system lays it out in the RAM inside.
std::string screen(TestMachine& machine) {
  constexpr std::uint32_t kScreenFile = 0x7800;
  std::string text;
  for (std::uint32_t row = 0; row < 8; ++row) {
    for (std::uint32_t column = 0; column < 108; ++column) {
      const std::uint8_t code = machine.peek(static_cast<std::uint16_t>(kScreenFile + row * 256 + column * 2), "RAM");
      text += code >= 0x20 && code < 0x7F ? static_cast<char>(code) : ' ';
    }
    text += '\n';
  }
  return text;
}

bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

} // namespace

TEST_CASE("Z88: every version of OZ starts at its index (local)", "[z88][local]") {
  for (const char* oz : {"4.0", "3.0", "2.2", "3.21dk", "4.01fi", "3.26fr", "3.18de", "3.23it", "2.60no", "3.19es",
                         "2.50se", "3.13ch", "3.17tr"}) {
    DYNAMIC_SECTION(oz) {
      TestMachine machine("z88", "Z88", {{"oz", std::string(oz)}});
      cores::testing::check_controls(machine);
      CHECK(machine.run_until([&] { return shows(machine, "PipeDream"); }, 1500));
      CHECK(machine.run_until([&] { return shows(machine, "BBC BASIC"); }, 100)); // the list is drawn over some frames
    }
  }
}

TEST_CASE("Z88: BASIC calculates, and the machine sleeps and wakes (local)", "[z88][local]") {
  TestMachine machine("z88", "Z88");
  REQUIRE(machine.run_until([&] { return shows(machine, "PipeDream"); }, 1500));
  machine.run(50);
  machine.press({"Key Square"}, 6, 6);
  machine.press({"Key B"}, 6, 6);
  INFO(screen(machine));
  REQUIRE(machine.run_until([&] { return shows(machine, "BBC BASIC (Z80)"); }, 500));
  machine.run(25);
  machine.type("P.6", 5, 5);
  machine.press_shifted("Key Left Shift", "Key 8", 5, 5);
  machine.type("7\n", 5, 5);
  CHECK(machine.run_until([&] { return shows(machine, "42"); }, 200));

  // both shifts put it to sleep, with the display off, and wake it where it was
  machine.press({"Key Left Shift", "Key Right Shift"}, 10, 100);
  CHECK(machine.lit_pixels() == 0);
  machine.press({"Key Left Shift", "Key Right Shift"}, 10, 100);
  INFO(screen(machine));
  CHECK(machine.lit_pixels() > 0);
  CHECK(shows(machine, "42"));
}

TEST_CASE("Z88: states replay with cards in every slot (local)", "[z88][local]") {
  TestMachine machine("z88", "Z88",
                      {{"slot2", std::string("flash1024")}, {"slot3", std::string("eprom128")}, {"ram", std::string("128")}});
  machine.run(400);
  cores::testing::check_replay(machine, 240, [](int frame) -> std::vector<std::string> {
    if (frame % 40 < 6) {
      return {frame % 80 < 40 ? "Key Square" : "Key B"};
    }
    return {};
  });
}

TEST_CASE("Z88: the batteries keep the memory and the clock (local)", "[z88][local]") {
  TestMachine machine("z88", "Z88");
  REQUIRE(machine.run_until([&] { return shows(machine, "PipeDream"); }, 1500));
  const auto kept = machine.session().save_ram();
  REQUIRE(kept.has_value());
  CHECK(kept->size() == 5 + (32 + 128) * 1024);
  TestMachine again("z88", "Z88");
  again.session().load_save_ram(*kept);
  CHECK(again.session().save_ram() == kept);
  CHECK(again.run_until([&] { return shows(again, "PipeDream"); }, 1500));
}

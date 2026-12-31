// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Commander X16: starting BASIC, typing, programs from a card and from a cartridge, the management controller and
// the clock chip over I2C, the pads, and states.

#include "cores/shared/tests/test_machine.h"
#include "cores/x16/i2c_bus.h"
#include "cores/x16/programs.h"
#include "cores/x16/smc.h"
#include "devices/storage/cartridge/x16_crt/x16_cartridge.h"
#include "host/typing/typist.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;
using cores::x16::I2cBus;
using cores::x16::Smc;
using devices::Mcp7940n;
using devices::X16Cartridge;

constexpr int kSecond = 60;
constexpr std::uint32_t kScreen = 0x1B000; // in VERA's memory: 256 bytes a row, a character and its colours

std::string screen(TestMachine& machine) {
  constexpr std::uint32_t kRows = 60;
  constexpr std::uint32_t kColumns = 80;
  auto* memory = machine.session().core().service<emu::MemoryDomains>()->find("VRAM");
  REQUIRE(memory != nullptr);
  std::string text;
  for (std::uint32_t row = 0; row < kRows; ++row) {
    for (std::uint32_t column = 0; column < kColumns; ++column) {
      const int code = memory->peek(kScreen + row * 256 + column * 2) & 0x7F;
      text += static_cast<char>(code < 0x20 ? code + 0x40 : code < 0x40 ? code : ' ');
    }
    text += '\n';
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

bool ready(TestMachine& machine) {
  return machine.run_until([&] { return shows(machine, "READY."); }, 10 * kSecond);
}

void type(TestMachine& machine, std::string_view text) {
  host::Typist typist(machine.session().core(), "x16");
  typist.type(text);
  while (typist.busy()) {
    auto input = machine.session().make_input();
    typist.fill(input);
    machine.session().run_frame(input);
  }
  machine.run(kSecond / 2);
}

std::vector<std::uint8_t> bytes(std::string_view text) { return {text.begin(), text.end()}; }

// One byte over the bus, as the KERNAL does it, and what the other end answers.
class Master {
public:
  explicit Master(I2cBus& bus) : bus_(bus) {}
  void start() {
    set(true, true);
    set(true, false);
    set(false, false);
  }
  void stop() {
    set(false, false);
    set(true, false);
    set(true, true);
  }
  bool send(int value) {
    for (int bit = 7; bit >= 0; --bit) {
      clock((value >> bit) & 1);
    }
    return !clock(1);
  }
  int receive(bool more) {
    int value = 0;
    for (int bit = 0; bit < 8; ++bit) {
      value = (value << 1) | (clock(1) ? 1 : 0);
    }
    clock(more ? 0 : 1);
    return value;
  }

private:
  void set(bool clock, bool data) { bus_.set_lines(clock, data); }
  bool clock(int data) {
    set(false, data != 0);
    set(true, data != 0);
    const bool line = bus_.data();
    set(false, data != 0);
    return line;
  }
  I2cBus& bus_;
};

} // namespace

TEST_CASE("X16: the controller and the clock over I2C", "[x16]") {
  Smc smc;
  smc.power_on();
  Mcp7940n clock(1000);
  I2cBus bus(smc, clock);
  bus.reset();
  Master master(bus);

  master.start();
  CHECK_FALSE(master.send(0x50 << 1)); // nobody
  master.stop();

  // Three bytes into the clock's memory, and out again
  master.start();
  CHECK(master.send(0x6F << 1));
  for (const int value : {0x20, 0xA5, 0x5A, 0xFF}) {
    CHECK(master.send(value));
  }
  master.stop();
  master.start();
  CHECK(master.send(0x6F << 1));
  CHECK(master.send(0x20));
  master.start();
  CHECK(master.send((0x6F << 1) | 1));
  CHECK(master.receive(true) == 0xA5);
  CHECK(master.receive(true) == 0x5A);
  CHECK(master.receive(false) == 0xFF);
  master.stop();

  smc.key(31, true);
  smc.key(31, false);
  const auto next_key = [&] {
    master.start();
    CHECK(master.send((0x42 << 1) | 1));
    const int value = master.receive(false);
    master.stop();
    return value;
  };
  CHECK(next_key() == 31);
  CHECK(next_key() == (31 | 0x80));
  CHECK(next_key() == 0);

  // A mouse with a wheel sends four bytes
  master.start();
  CHECK(master.send(0x42 << 1));
  CHECK(master.send(0x20));
  CHECK(master.send(3));
  master.stop();
  smc.mouse(5, 3, 1);
  master.start();
  CHECK(master.send(0x42 << 1));
  CHECK(master.send(0x40));
  CHECK(master.send(0x42));
  master.stop();
  master.start();
  CHECK(master.send((0x42 << 1) | 1));
  CHECK(master.receive(true) == 0x29); // left button, downwards
  CHECK(master.receive(true) == 5);
  CHECK(master.receive(true) == 0xFD);
  CHECK(master.receive(false) == 0);
  master.stop();

  master.start();
  CHECK(master.send(0x42 << 1));
  CHECK(master.send(2));
  CHECK(master.send(0));
  master.stop();
  CHECK(smc.take_request() == Smc::Request::kReset);
  CHECK(smc.take_request() == Smc::Request::kNone);
}

TEST_CASE("X16: a cartridge file read and written", "[x16]") {
  X16Cartridge cartridge;
  cartridge.title = "Test";
  cartridge.version = "1.0";
  cartridge.banks[0] = {X16Cartridge::BankType::kRom, std::vector<std::uint8_t>(X16Cartridge::kBankSize, 0x11)};
  cartridge.banks[2] = {X16Cartridge::BankType::kBatteryRam, std::vector<std::uint8_t>(X16Cartridge::kBankSize, 0x22)};
  const auto file = cartridge.write();
  REQUIRE(X16Cartridge::recognise(file));
  const X16Cartridge again = X16Cartridge::read(file);
  CHECK(again.title == "Test");
  CHECK(again.version == "1.0");
  CHECK(again.banks[1].data.empty());
  CHECK(again.banks[2].type == X16Cartridge::BankType::kFilledBatteryRam);
  CHECK(again.banks[2].data[0] == 0x22);
  auto cut = file;
  cut.pop_back();
  CHECK_THROWS(X16Cartridge::read(cut));
}

TEST_CASE("X16: a card is made for programs only", "[x16]") {
  const auto text = bytes("read me");
  const auto program = bytes("10 PRINT 1\n");
  const std::vector<emu::NamedFile> without{{"README.TXT", text}};
  const std::vector<emu::NamedFile> with{{"GAME/README.TXT", text}, {"GAME/GAME.BAS", program}};
  CHECK_FALSE(cores::x16::card_with(without));
  const auto card = cores::x16::card_with(with);
  REQUIRE(card);
  CHECK(cores::x16::is_card_image(*card));
}

TEST_CASE("X16: BASIC starts and runs what is typed", "[x16]") {
  TestMachine machine("x16", "x16");
  check_controls(machine);
  REQUIRE(ready(machine));
  INFO(screen(machine));
  CHECK(shows(machine, "512K HIGH RAM"));
  type(machine, "PRINT 1234*2;\"!\"\n");
  CHECK(shows(machine, " 2468 !"));
  type(machine, "PRINT TI$;DA$\n");
  CHECK(shows(machine, "20240101"));
}

TEST_CASE("X16: programs start from a card by themselves", "[x16]") {
  const std::vector<std::uint8_t> basic{0x01, 0x08, 0x0C, 0x08, 0x0A, 0x00, 0x99, '"', 'A', 'B', 'C', '"', 0, 0, 0};
  // LDA #"!": JSR $FFD2: RTS, at $4000
  const std::vector<std::uint8_t> code{0x00, 0x40, 0xA9, 0x21, 0x20, 0xD2, 0xFF, 0x60};
  struct Case {
    std::string name;
    std::vector<std::uint8_t> data;
    std::string shown;
  };
  const std::vector<Case> cases{{"abc.prg", basic, "ABC"},
                                {"code.prg", code, "!"},
                                {"text.bas", bytes("10 print \"hello\"\r\n20 print 6*7\r\n"), " 42"},
                                {"source.basl", bytes("X=6\nLOOP:\nPRINT X*111\n"), " 666"}};
  for (const Case& one : cases) {
    INFO(one.name);
    TestMachine machine("x16", "x16");
    machine.insert("sd", one.data, one.name);
    machine.run(8 * kSecond);
    INFO(screen(machine));
    CHECK(shows(machine, one.shown));
    CHECK_FALSE(shows(machine, "ERROR"));
  }
}

TEST_CASE("X16: a cartridge starts instead of BASIC", "[x16]") {
  X16Cartridge cartridge;
  std::vector<std::uint8_t> bank(X16Cartridge::kBankSize);
  // CX16 at $C000, which the KERNAL looks for, then: LDA #$5A: STA $0400: BRA to itself
  const std::vector<std::uint8_t> program{'C', 'X', '1', '6', 0xA9, 0x5A, 0x8D, 0x00, 0x04, 0x80, 0xFE};
  std::copy(program.begin(), program.end(), bank.begin());
  cartridge.banks[0] = {X16Cartridge::BankType::kRom, bank};
  cartridge.banks[1] = {X16Cartridge::BankType::kRam,
                        std::vector<std::uint8_t>(X16Cartridge::kBankSize, 0)};
  TestMachine machine("x16", "x16");
  machine.insert("cart", cartridge.write(), "test.crt");
  const auto* info = machine.session().core().service<emu::CartridgeInfo>();
  REQUIRE(info != nullptr);
  const auto report = info->cartridge_report();
  REQUIRE(report.has_value());
  CHECK(report->name == "test.crt");
  CHECK(report->rom == "16K: 1 bank of 16K");
  CHECK(report->ram == "16K: 1 bank of 16K");
  machine.run(4 * kSecond);
  CHECK(machine.peek(0x0400) == 0x5A);
  CHECK(machine.peek(0x0001) == 32);
}

TEST_CASE("X16: the pads reach BASIC", "[x16]") {
  TestMachine machine("x16", "x16");
  REQUIRE(ready(machine));
  type(machine, "10 PRINT JOY(1):GOTO 10\nRUN\n");
  machine.press({"P1 Start", "P1 A"}, 60, 0);
  CHECK(shows(machine, " 2064")); // 16 and 2048
}

TEST_CASE("X16: a state comes back exactly", "[x16]") {
  TestMachine machine("x16", "x16");
  machine.insert("sd", bytes("10 FOR I=0 TO 9999:PRINT I;:NEXT\n"), "count.bas");
  cores::testing::check_replay(machine, 6 * kSecond, [](int frame) {
    return frame % 40 < 8 ? std::vector<std::string>{"Key A", "P1 Up"} : std::vector<std::string>{};
  });
}

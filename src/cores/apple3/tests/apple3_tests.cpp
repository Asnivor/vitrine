// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Apple III: its banks and X bytes, the keyboard and the joysticks' converter, the ROM's tests, SOS and Business
// BASIC from disk, the Apple II emulation, and states.

#include "cores/apple3/game_port.h"
#include "cores/apple3/keyboard.h"
#include "cores/apple3/memory.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::apple3::Memory;
using cores::testing::TestMachine;

const std::filesystem::path kDisks = cores::testing::kLocalData / "apple3" / "dsk";
constexpr const char* kCore = "apple3";
constexpr const char* kPlus = "apple3plus";
constexpr int kSecond = 60;

std::filesystem::path disk(const std::string& name) {
  const std::filesystem::path folder = kDisks / name;
  if (std::filesystem::exists(folder)) {
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
      return entry.path();
    }
  }
  return folder / (name + ".dsk");
}

// The text screen's rows, of 40 characters or of 80, without the blanks at their ends.
std::string screen(TestMachine& machine, int columns) {
  constexpr int kRows = 24;
  std::string text;
  for (int row = 0; row < kRows; ++row) {
    const int address = 0x400 + row % 8 * 0x80 + row / 8 * 0x28;
    std::string line;
    for (int column = 0; column < columns; ++column) {
      const int place = columns == 80 ? address + column / 2 + column % 2 * 0x400 : address + column;
      const char character = static_cast<char>(machine.peek(static_cast<std::uint16_t>(place)) & 0x7F);
      line += character < ' ' ? ' ' : character;
    }
    line.erase(line.find_last_not_of(' ') + 1);
    text += line + "\n";
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) {
  return screen(machine, 80).find(text) != std::string::npos || screen(machine, 40).find(text) != std::string::npos;
}

void type(TestMachine& machine, std::string_view text) {
  constexpr int kHold = 4;
  for (const char character : text) {
    if (character == '\n') {
      machine.press({"Key Return"}, kHold, kSecond / 2);
    } else if (character == '*') {
      machine.press_shifted("Key Shift", "Key 8", kHold, kHold);
    } else if (character == '"') {
      machine.press_shifted("Key Shift", "Key '", kHold, kHold);
    } else {
      machine.type(std::string(1, character), kHold, kHold);
    }
  }
}

void boot(TestMachine& machine, const std::string& name) {
  machine.insert_file("disk1", disk(name));
  machine.press({"Power"}, 2, 0);
}

} // namespace

TEST_CASE("Apple III banks", "[apple3]") {
  Memory memory(128 * 1024); // four banks: 0 to 2, and the system's
  memory.power_on();
  constexpr std::uint8_t kPlain = cores::apple3::kPlainStack; // RAM everywhere
  const auto set = [&](int zero_page, int bank) {
    memory.set_registers(kPlain, static_cast<std::uint8_t>(zero_page), static_cast<std::uint8_t>(0xF0 | bank));
  };
  for (int bank = 0; bank < 3; ++bank) {
    set(0, bank);
    memory.write(0x2000, static_cast<std::uint8_t>(0x10 + bank));
    memory.write(0x9FFF, static_cast<std::uint8_t>(0x20 + bank));
  }
  memory.write(0x0200, 0x31);
  memory.write(0xA000, 0x32);
  memory.write(0xFFFF, 0x33);
  CHECK(memory.ram()[0x00000] == 0x10);
  CHECK(memory.ram()[0x08000] == 0x11);
  CHECK(memory.ram()[0x17FFF] == 0x22);
  CHECK(memory.system()[0x0200] == 0x31);
  CHECK(memory.system()[0x2000] == 0x32);
  CHECK(memory.system()[0x7FFF] == 0x33);
  set(0, 3); // the system bank can't be switched in
  CHECK(memory.read(0x2000, true) == 0x12);

  // The zero page is any page of the 64K, and the stack is beside it when it isn't at 0100.
  set(0x20, 1);
  CHECK(memory.read(0x00, false) == 0x11);
  set(0xA0, 1);
  CHECK(memory.read(0x00, false) == 0x32);
  memory.set_registers(0, 0x02, 0xF0);
  memory.write(0x0110, 0x44);
  CHECK(memory.system()[0x0310] == 0x44);

  memory.set_registers(kPlain | cores::apple3::kWriteProtect, 0, 0xF0);
  memory.write(0xFFFF, 0x55);
  memory.write(0xA000, 0x56);
  CHECK(memory.read(0xFFFF, false) == 0x33);
  CHECK(memory.read(0xA000, false) == 0x56);
}

TEST_CASE("Apple III pointers with an X byte", "[apple3]") {
  Memory memory(256 * 1024);
  memory.power_on();
  memory.set_registers(cores::apple3::kPlainStack, 0x1A, 0xF0);
  memory.write(0x0010, 0x00); // a pointer to 9000 at 1A10
  memory.write(0x0011, 0x90);
  memory.poke(0x1611, 0x81); // its X byte: banks 1 and 2
  memory.ram()[0x8000 + 0x9000] = 0x77;

  static_cast<void>(memory.read(0x5000, true));
  CHECK(memory.read(0x0010, false) == 0x00);
  CHECK(memory.read(0x0011, false) == 0x90);
  CHECK(memory.device_at(0xFFD0, false) == Memory::Device::kNone); // even the VIAs are out of the way
  CHECK(memory.read(0x9000, false) == 0x77);
  memory.write(0x9001, 0x78);
  CHECK(memory.ram()[0x8000 + 0x9001] == 0x78);

  static_cast<void>(memory.read(0x5000, true)); // the next instruction
  CHECK(memory.device_at(0xFFD0, false) == Memory::Device::kVia0);
  CHECK(memory.read(0x9000, false) == 0x00);

  memory.poke(0x1611, 0x01); // without its top bit it is an ordinary pointer
  static_cast<void>(memory.read(0x0011, false));
  CHECK(memory.read(0x9000, false) == 0x00);
}

TEST_CASE("Apple III keyboard codes", "[apple3]") {
  emu::ControllerDefinition controller("test");
  cores::apple3::Keyboard keyboard(controller, true);
  const auto strike = [&](std::initializer_list<const char*> names) {
    keyboard.sample(emu::InputFrame(controller));
    keyboard.clear_strobe();
    emu::InputFrame input(controller);
    for (const char* name : names) {
      input.set_pressed(*controller.find_button(name), true);
    }
    CHECK(keyboard.sample(input));
    CHECK((keyboard.data() & 0x80) != 0);
    return (keyboard.data() & 0x7F) | (keyboard.modifiers() & 0x80);
  };
  CHECK(strike({"Key A"}) == 'A');
  CHECK((keyboard.modifiers() & 0x02) == 0);
  CHECK(strike({"Key Shift", "Key A"}) == 'A');
  CHECK((keyboard.modifiers() & 0x02) != 0);
  CHECK(strike({"Key Ctrl", "Key C"}) == 0x03);
  CHECK((keyboard.modifiers() & 0x04) == 0);
  CHECK(strike({"Key 6"}) == '6');
  CHECK(strike({"Key Shift", "Key 6"}) == '^');
  CHECK(strike({"Key Shift", "Key '"}) == '"');
  CHECK(strike({"Key Shift", "Key \\"}) == '|');
  CHECK(strike({"Key Return"}) == 0x0D);
  CHECK(strike({"Key Esc"}) == 0x9B);
  CHECK(strike({"Key Left"}) == 0x88);
  CHECK(strike({"Keypad 5"}) == 0xB5);
  CHECK(strike({"Key Delete"}) == 0x7F);

  // Held, it repeats after half a second, ten times a second.
  emu::InputFrame held(controller);
  held.set_pressed(*controller.find_button("Key X"), true);
  int given = 0;
  for (int frame = 0; frame < 60; ++frame) {
    given += keyboard.sample(held) ? 1 : 0;
  }
  CHECK(given == 1 + 5);
}

TEST_CASE("Apple III joystick converter", "[apple3]") {
  emu::ControllerDefinition controller("test");
  cores::apple3::GamePort port(controller);
  const auto measure = [&](int position) {
    emu::InputFrame input(controller);
    input.set_axis(*controller.find_axis("P1 Stick X"), position);
    port.sample(input);
    port.reset();
    port.control(0x9); // P1's X
    port.control(0xC);
    for (int cell = 0; cell < 500; ++cell) {
      port.tick();
    }
    port.control(0xD);
    int cells = 0;
    while (port.busy() && cells < 10'000) {
      port.tick();
      ++cells;
    }
    return cells;
  };
  const int low = measure(0);
  const int middle = measure(128);
  const int high = measure(255);
  CHECK(low < middle);
  CHECK(middle < high);
  CHECK(high < 10'000);
  CHECK((middle - low) == Catch::Approx(high - middle).epsilon(0.02));
}

TEST_CASE("Apple III serial printer setting", "[apple3]") {
  TestMachine machine(kCore, kCore);
  const auto* printer = machine.session().core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  auto* bus = machine.session().core().service<emu::MemoryDomains>()->find("System Bus");
  REQUIRE(bus != nullptr);
  const std::vector<std::uint8_t> program{0xA9, 'H', 0x8D, 0xF0, 0xC0, 0x4C, 0x05, 0x20}; // LDA #'H', STA $C0F0
  for (std::size_t at = 0; at < program.size(); ++at) {
    bus->poke(0x2000 + at, program[at]);
  }
  REQUIRE(machine.session().core().service<emu::Debuggable>()->set_register("PC", 0x2000));
  std::string text;
  for (int frame = 0; frame < 3; ++frame) {
    machine.run(1);
    text.append(printer->printed().begin(), printer->printed().end());
  }
  CHECK(text == "H");

  TestMachine no_printer(kCore, kCore, {{"printer", false}});
  CHECK(no_printer.session().core().service<emu::Printer>() == nullptr);
}

TEST_CASE("Apple III without a disk (local)", "[apple3][local]") {
  TestMachine machine(kCore, kCore);
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(59.9227).epsilon(0.0001));
  const bool asks = machine.run_until([&] { return shows(machine, "RETRY"); }, 20 * kSecond);
  INFO(screen(machine, 40));
  REQUIRE(asks); // it has passed its own tests
  CHECK(machine.lit_pixels() > 0);
  cores::testing::check_controls(machine);
  TestMachine plus(kCore, kPlus);
  cores::testing::check_controls(plus);
}

TEST_CASE("Apple III memory sizes pass the ROM's test (local)", "[apple3][local]") {
  for (const char* size : {"128", "256", "512"}) {
    INFO(size);
    TestMachine machine(kCore, kCore, {{"ram", std::string(size)}});
    CHECK(machine.run_until([&] { return shows(machine, "RETRY"); }, 30 * kSecond));
  }
}

TEST_CASE("Apple III Business BASIC runs a typed line (local)", "[apple3][local]") {
  TestMachine machine(kCore, kCore);
  boot(machine, "Apple III Business BASIC v1.1 (1981)(Apple)");
  const bool started = machine.run_until([&] { return screen(machine, 80).find("\n)") != std::string::npos; },
                                         60 * kSecond);
  INFO(screen(machine, 80));
  REQUIRE(started);
  type(machine, "PRINT 6*7\n");
  machine.run(kSecond);
  INFO(screen(machine, 80));
  CHECK(screen(machine, 80).find("\n42\n") != std::string::npos);
  type(machine, "CATALOG\n");
  CHECK(machine.run_until([&] { return shows(machine, "SOS.KERNEL") || shows(machine, "SOS.INTERP"); }, 20 * kSecond));
}

TEST_CASE("Apple III passes its Confidence Program's checks (local)", "[apple3][local]") {
  TestMachine machine(kCore, kCore);
  boot(machine, "Apple III Confidence Program v1.1 (1981)(Apple)");
  REQUIRE(machine.run_until([&] { return shows(machine, "Machine Configuration"); }, 60 * kSecond));
  machine.run(2 * kSecond);
  type(machine, "\n");
  REQUIRE(machine.run_until([&] { return shows(machine, "ACIA"); }, 60 * kSecond));
  machine.run(5 * kSecond);
  INFO(screen(machine, 80));
  // The memory, the drives, both VIAs' timers, shift registers and interrupts, and the serial chip.
  CHECK(shows(machine, "Memory Map good for: 256K"));
  CHECK_FALSE(shows(machine, " err"));
  CHECK_FALSE(shows(machine, "detected"));
}

TEST_CASE("Apple III disks start (local)", "[apple3][local]") {
  const char* const kNames[] = {"Apple III System Utilities v1.2 (1983)(Apple)",
                                "Atomic Defense (1982)(Hertzfeld, Andy)",
                                "Apple III System Demonstrations v1.2 (1981)(Apple)",
                                "Apple Chomp (1984)(Kunesh, Dan A.)",
                                "Sandman v1.3 (1986)(On Three)(US)",
                                "Apple III Confidence Program v1.1 (1981)(Apple)",
                                "Apple II Emulation Mode (19xx)(-)"};
  for (const char* name : kNames) {
    INFO(name);
    TestMachine machine(kCore, kPlus);
    boot(machine, name);
    machine.run(45 * kSecond); // past the words that SOS shows as it starts
    CHECK(machine.run_until([&] { return machine.lit_pixels() > 100; }, 35 * kSecond));
    machine.run(5 * kSecond);
    INFO(screen(machine, 80));
    CHECK_FALSE(shows(machine, "RETRY"));
    CHECK_FALSE(shows(machine, "I/O ERROR"));
    CHECK_FALSE(shows(machine, "NOT FOUND"));
    CHECK_FALSE(shows(machine, "SYSTEM FAILURE"));
    CHECK(machine.lit_pixels() > 100);
  }
}

TEST_CASE("Apple III becomes an Apple II (local)", "[apple3][local]") {
  TestMachine machine(kCore, kCore);
  boot(machine, "Original Apple II Emulation Disk (19xx)(WAP III SIG)(PD)(Side A & B)[3EMM-01]");
  REQUIRE(machine.run_until([&] { return shows(machine, "SELECT FIRMWARE OPTION"); }, 30 * kSecond));
  machine.run(kSecond);
  type(machine, "2"); // Applesoft
  REQUIRE(machine.run_until([&] { return shows(machine, "AND PRESS THE RETURN KEY"); }, 30 * kSecond));
  machine.insert_file("disk1", cores::testing::kLocalData / "apple2" / "os" / "Apple DOS v3.3 (1980)(Apple).do");
  machine.run(kSecond);
  type(machine, "\n");
  REQUIRE(machine.run_until([&] { return shows(machine, "DOS VERSION 3.3"); }, 40 * kSecond));
  machine.run(5 * kSecond);
  type(machine, "PRINT 6*7\n");
  machine.run(kSecond);
  INFO(screen(machine, 40));
  CHECK(shows(machine, "\n42\n"));
}

TEST_CASE("Apple III writes to its disks (local)", "[apple3][local]") {
  TestMachine machine(kCore, kCore);
  boot(machine, "Apple III Business BASIC v1.1 (1981)(Apple)");
  REQUIRE(machine.run_until([&] { return screen(machine, 80).find("\n)") != std::string::npos; }, 60 * kSecond));
  auto* bay = machine.session().core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  bay->set_write_protected(machine.slot("disk1"), false);
  CHECK_FALSE(bay->written(machine.slot("disk1"), 0).has_value()); // nothing has been
  type(machine, "10 PRINT 6*7\nSAVE VITRINE\n");
  machine.run(15 * kSecond);
  type(machine, "CATALOG\n");
  CHECK(machine.run_until([&] { return shows(machine, "VITRINE         01/24/84 10:0"); }, 20 * kSecond));
  INFO(screen(machine, 80));
  const auto after = bay->written(machine.slot("disk1"), 0);
  REQUIRE(after.has_value());

  TestMachine second(kCore, kCore);
  second.insert("disk1", after->image, "saved.dsk");
  second.press({"Power"}, 2, 0);
  REQUIRE(second.run_until([&] { return screen(second, 80).find("\n)") != std::string::npos; }, 60 * kSecond));
  type(second, "RUN VITRINE\n");
  CHECK(second.run_until([&] { return shows(second, "\n42\n"); }, 20 * kSecond));
}

TEST_CASE("Apple III states replay exactly (local)", "[apple3][local]") {
  TestMachine machine(kCore, kCore);
  boot(machine, "Apple III Business BASIC v1.1 (1981)(Apple)");
  // Through the loading, and with a key held at the end.
  cores::testing::check_replay(machine, 20 * kSecond, [](int frame) -> std::vector<std::string> {
    return frame % 40 < 4 ? std::vector<std::string>{"Key A"} : std::vector<std::string>{};
  });
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Epson HX-20: its microcassette drive, its ROM cartridge and the computer on its serial port by themselves, then the
// machine: being set up, BASIC, the tapes, the serial port, both printers, option ROMs, the switch and the battery.

#include "cores/hx20/microcassette.h"
#include "cores/hx20/rom_cartridge.h"
#include "cores/hx20/serial_computer.h"
#include "cores/shared/tests/test_machine.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::hx20::Microcassette;
using cores::hx20::RomCartridge;
using cores::hx20::SerialComputer;
using cores::testing::TestMachine;

std::vector<std::uint8_t> bytes(std::string_view text) { return {text.begin(), text.end()}; }

std::vector<std::uint8_t> blank_tape() {
  devices::TapeBlock block;
  block.type = devices::TapeBlockType::CswRecording;
  block.periods = {1000};
  block.levels = {0};
  return devices::write_csw({block});
}

// ---- the microcassette drive by itself ----
constexpr std::uint8_t kStop = 0x00;
constexpr std::uint8_t kPlay = 0x01;
constexpr std::uint8_t kRewind = 0x08;
constexpr std::uint8_t kForward = 0x11;
constexpr std::uint8_t kTurnHead = 0x20;
constexpr std::uint8_t kRecord = 0x81;

void command(Microcassette& drive, std::uint8_t value) {
  for (int bit = 7; bit >= 0; --bit) {
    drive.set_command_data(((value >> bit) & 1) != 0);
    drive.set_clock(true);
    drive.set_clock(false);
  }
}
void run(Microcassette& drive, int cycles) {
  for (int done = 0; done < cycles; ++done) {
    drive.advance(1);
  }
}
void put_head_on(Microcassette& drive) {
  command(drive, kTurnHead);
  run(drive, Microcassette::kClockHz * 3 / 10);
  command(drive, kStop);
}

// ---- the machine ----
// The four lines of twenty characters that the ROM keeps at &0220.
std::string screen(TestMachine& machine) {
  constexpr std::uint16_t kText = 0x0220;
  constexpr std::size_t kLetters = 80;
  std::string text;
  for (const std::uint8_t letter : machine.memory(kText, kLetters)) {
    text += letter >= 0x20 && letter < 0x7F ? static_cast<char>(letter) : ' ';
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

constexpr int kHold = 6; // frames

// Types on the American keyboard.
void type_line(TestMachine& machine, std::string_view text) {
  constexpr std::string_view kShifted = "!\"#$%&'()_={}|^+*<>?";
  constexpr std::string_view kPlain = "1234567890-[]\\@;:,./";
  for (const char letter : text) {
    const std::size_t at = kShifted.find(letter);
    if (at != std::string_view::npos) {
      machine.press_shifted("Key Shift", "Key " + std::string(1, kPlain[at]), kHold, kHold);
    } else {
      machine.type(std::string_view(&letter, 1), kHold, kHold);
    }
  }
  machine.press({"Key Return"}, kHold, kHold);
}

// A new machine's first start, which clears its memory, and BASIC from the menu. The Scandinavian keyboards have the
// menu's letter two to the right of the 0.
void set_up(TestMachine& machine, const std::string& at = "Key @") {
  const bool menu = machine.run_until([&] { return shows(machine, "MONITOR"); }, 600);
  INFO(screen(machine));
  REQUIRE(menu);
  machine.run(30);
  machine.press_shifted("Key Ctrl", at, kHold, kHold);
  const bool asks = machine.run_until([&] { return shows(machine, "DATE"); }, 300);
  INFO(screen(machine));
  REQUIRE(asks);
  machine.run(60); // the rest of the question
  type_line(machine, "070182123400");
  const bool again = machine.run_until([&] { return shows(machine, "MONITOR"); }, 300);
  INFO(screen(machine));
  REQUIRE(again);
  machine.run(30);
}
void start_basic(TestMachine& machine, const std::string& at = "Key @") {
  set_up(machine, at);
  machine.press({"Key 2"}, kHold, kHold);
  const bool basic = machine.run_until([&] { return shows(machine, "Bytes"); }, 300);
  INFO(screen(machine));
  REQUIRE(basic);
  machine.run(60);
}

} // namespace

TEST_CASE("HX-20: a ROM cartridge is read a bit at a time", "[hx20]") {
  std::vector<std::uint8_t> rom(0x2000, 0);
  rom[0] = 0xA5;
  rom[1] = 0x3C;
  RomCartridge cartridge;
  cartridge.insert(rom);
  cartridge.power_on();
  cartridge.set_power(true);
  cartridge.set_counter_clear(true);
  cartridge.set_counter_clear(false);
  cartridge.set_shift_enable(true);
  const auto next_byte = [&] {
    int value = 0;
    for (int bit = 0; bit < 8; ++bit) {
      cartridge.set_count_clock(bit != 0); // low for the first pulse, which loads
      cartridge.set_shift_clock(true);
      cartridge.set_shift_clock(false);
      value = (value << 1) | (cartridge.output() ? 1 : 0);
    }
    return value;
  };
  CHECK(next_byte() == 0xA5);
  CHECK(next_byte() == 0x3C); // the count clock fell in between
  cartridge.set_power(false);
  CHECK_FALSE(cartridge.output());
}

TEST_CASE("HX-20: the computer on the serial port sends its text bit by bit", "[hx20]") {
  constexpr int kBit = 10;
  SerialComputer computer(kBit * 1000, 1000);
  computer.insert(bytes("A\nB"));
  CHECK(computer.level());
  computer.set_lines(true, true);
  const auto next_byte = [&]() -> int {
    int waited = 0;
    while (computer.level()) {
      computer.advance(1);
      if (++waited > 1000 * kBit) {
        return -1;
      }
    }
    computer.advance(kBit + kBit / 2);
    int value = 0;
    for (int bit = 0; bit < 8; ++bit) {
      value |= computer.level() ? 1 << bit : 0;
      computer.advance(kBit);
    }
    CHECK(computer.level()); // the stop bit
    return value;
  };
  for (const int wanted : {0x41, 0x0D, 0x0A, 0x42, 0x0D}) {
    CHECK(next_byte() == wanted);
  }
  computer.set_lines(true, false);
  computer.advance(kBit * 100);
  CHECK(computer.level()); // it waits
  computer.set_lines(true, true);
  CHECK(next_byte() == 0x0A);
  CHECK(next_byte() == 0x1A);
  CHECK(next_byte() == -1);
  computer.set_lines(false, false);
  computer.set_lines(true, true);
  CHECK(next_byte() == 0x41);
}

TEST_CASE("HX-20: the microcassette records, rewinds and plays", "[hx20]") {
  Microcassette drive;
  CHECK_FALSE(drive.counter_line()); // no tape
  drive.add(blank_tape(), "blank.csw");
  CHECK(drive.counter_line());
  drive.set_power(true);
  drive.set_clock(true);
  CHECK(drive.data_line()); // it can be written
  CHECK_FALSE(drive.sense_line());
  put_head_on(drive);
  drive.set_clock(true);
  CHECK(drive.sense_line()); // the head is on the tape
  drive.set_clock(false);

  constexpr int kGap = 5000;
  constexpr int kHalf = 300;
  constexpr int kChanges = 200;
  command(drive, kRecord);
  run(drive, kGap);
  bool level = false;
  for (int change = 0; change < kChanges; ++change) {
    level = !level;
    drive.set_write_data(level);
    run(drive, kHalf);
  }
  run(drive, kGap);
  command(drive, kStop);
  const double end = drive.position_seconds();
  CHECK(end > 0.1);
  REQUIRE(drive.written(0).has_value());

  command(drive, kRewind);
  run(drive, Microcassette::kClockHz);
  CHECK(drive.position_seconds() == 0.0);
  const auto listen = [&] {
    command(drive, kPlay);
    int changes = 0;
    bool last = drive.data_line();
    for (int cycle = 0; cycle < 2 * kGap + kChanges * kHalf; ++cycle) {
      drive.advance(1);
      if (drive.data_line() != last) {
        last = !last;
        ++changes;
      }
    }
    command(drive, kStop);
    return changes;
  };
  CHECK(listen() >= kChanges - 1);

  // And from the file it is written back to.
  const auto file = drive.written(0);
  Microcassette other;
  other.add(file->image, "copy.csw");
  other.set_power(true);
  put_head_on(other);
  command(other, kPlay);
  int changes = 0;
  bool last = other.data_line();
  for (int cycle = 0; cycle < 2 * kGap + kChanges * kHalf; ++cycle) {
    other.advance(1);
    if (other.data_line() != last) {
      last = !last;
      ++changes;
    }
  }
  CHECK(changes >= kChanges - 1);

  // Fast forward is faster than play, and the counter turns.
  command(other, kForward);
  const double before = other.position_seconds();
  int turns = 0;
  bool counter = other.counter_line();
  for (int cycle = 0; cycle < Microcassette::kClockHz; ++cycle) {
    other.advance(1);
    if (other.counter_line() != counter) {
      counter = !counter;
      ++turns;
    }
  }
  CHECK(other.position_seconds() - before > 5.0);
  CHECK(turns >= 28); // 7.5 turns, four changes in each
  CHECK(turns <= 31);
  CHECK(other.set_write_protected(true));
  other.set_clock(true);
  CHECK_FALSE(other.data_line());
}

TEST_CASE("HX-20: set up, and BASIC", "[hx20][local]") {
  struct Machine {
    std::string model;
    std::string rom;
  };
  for (const Machine& kind : {Machine{"HX20", "1.1"}, Machine{"HX20", "1.0"}, Machine{"HX20E", "1.1"}}) {
    DYNAMIC_SECTION(kind.model << " " << kind.rom) {
      TestMachine::Sync sync{{"rom", kind.rom}};
      if (kind.model == "HX20E") {
        sync["country"] = std::string("norway"); // whose letters are where America's are
      }
      TestMachine machine("hx20", kind.model, sync);
      start_basic(machine, kind.model == "HX20E" ? "Key [" : "Key @");
      type_line(machine, "PRINT 6:PRINT 7000");
      const bool answered = machine.run_until([&] { return shows(machine, " 7000"); }, 120);
      INFO(screen(machine));
      CHECK(answered);
      CHECK(machine.lit_pixels() > 100);
      check_controls(machine);
    }
  }
}

TEST_CASE("HX-20: the switches give each country its letters", "[hx20][local]") {
  const auto letter = [](const std::string& country) {
    TestMachine machine("hx20", "HX20", {{"country", country}});
    start_basic(machine);
    machine.press({"Key ["}, kHold, kHold);
    machine.run(30);
    return machine.picture();
  };
  const auto american = letter("usa");
  CHECK(letter("england") == american); // which differ in the pound sign alone
  CHECK(letter("spain") != american);
  CHECK(letter("germany") != american);
}

TEST_CASE("HX-20: a listing comes in by the serial port and runs", "[hx20][local]") {
  TestMachine machine("hx20", "HX20");
  std::string program;
  for (int line = 10; line < 200; line += 10) {
    program += std::to_string(line) + " A=A+1:REM " + std::string(40, 'x') + "\n";
  }
  program += "200 PRINT \"SUM\";A\n";
  machine.insert("serial", bytes(program), "SUM.ASC");
  start_basic(machine);
  type_line(machine, "LOAD\"COM0:(68N2F)\",R");
  const bool ran = machine.run_until([&] { return shows(machine, "SUM 19"); }, 2400);
  INFO(screen(machine));
  CHECK(ran);
}

TEST_CASE("HX-20: a program goes to a microcassette and comes back", "[hx20][local]") {
  TestMachine machine("hx20", "HX20");
  machine.insert("microcassette", blank_tape(), "blank.csw");
  start_basic(machine);
  type_line(machine, "WIND");
  machine.run(300);
  type_line(machine, "10 PRINT \"BACK\"");
  type_line(machine, "SAVE\"CAS0:T\"");
  machine.run(3000);
  type_line(machine, "NEW");
  type_line(machine, "WIND");
  machine.run(600);
  type_line(machine, "LOAD\"CAS0:T\",R");
  const bool ran = machine.run_until([&] { return shows(machine, "BACK"); }, 6000);
  INFO(screen(machine));
  CHECK(ran);
}

TEST_CASE("HX-20: a program goes to a cassette recorder and comes back", "[hx20][local]") {
  TestMachine machine("hx20", "HX20");
  start_basic(machine);
  type_line(machine, "10 PRINT \"BA\";\"CK\"");
  machine.run(60);
  machine.press({"Record Tape"});
  type_line(machine, "SAVE\"CAS1:T\"");
  machine.run(3000);
  machine.press({"Stop Tape"});
  machine.press({"Rewind Tape"});
  type_line(machine, "NEW");
  machine.run(60);
  type_line(machine, "LOAD\"CAS1:T\",R");
  machine.press({"Play Tape"});
  const bool ran = machine.run_until([&] { return shows(machine, "BACK"); }, 6000);
  INFO(screen(machine));
  CHECK(ran);
}

TEST_CASE("HX-20: its printer, and one on the serial port", "[hx20][local]") {
  TestMachine machine("hx20", "HX20");
  start_basic(machine);
  const auto* printer = machine.session().core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  REQUIRE(printer->dot_width() == 144);
  std::string paper;
  std::size_t rows = 0;
  int dots = 0;
  const auto listen = [&](int frames) {
    for (int frame = 0; frame < frames; ++frame) {
      machine.run(1);
      for (const std::uint8_t letter : printer->printed()) {
        paper += static_cast<char>(letter);
      }
      rows += printer->printed_dots().size() / 18;
      for (const std::uint8_t part : printer->printed_dots()) {
        dots += part != 0 ? 1 : 0;
      }
    }
  };
  type_line(machine, "LPRINT \"HELLO\"");
  listen(300);
  CHECK(rows >= 8);
  CHECK(dots > 15);
  type_line(machine, "OPEN\"O\",#1,\"COM0:(68N2F)\":PRINT#1,\"HELLO\":CLOSE");
  listen(300);
  CHECK(paper.find("HELLO") != std::string::npos);
}

TEST_CASE("HX-20: the switch, the reset button and the battery", "[hx20][local]") {
  TestMachine machine("hx20", "HX20");
  start_basic(machine);
  type_line(machine, "MEMSET &H1000");
  machine.run(120); // it misses keys meanwhile
  type_line(machine, "POKE &HA50,42");
  machine.run(120);
  CHECK(machine.peek(0x0A50) == 42);
  machine.press({"Power Switch"});
  machine.run(120);
  CHECK(machine.lit_pixels() == 0);
  machine.run(600);
  machine.press({"Power Switch"});
  const bool back = machine.run_until([&] { return machine.lit_pixels() > 0 && shows(machine, "BASIC"); }, 300);
  INFO(screen(machine));
  CHECK(back);
  CHECK(machine.peek(0x0A50) == 42);

  auto* battery = machine.session().core().service<emu::SaveRam>();
  REQUIRE(battery != nullptr);
  const auto kept = battery->save_ram();
  machine.press({"Reset"});
  machine.run(120);
  CHECK(shows(machine, "BASIC"));
  CHECK(machine.peek(0x0A50) == 42);
  machine.press({"Power"}); // the battery out
  machine.run(120);
  CHECK(machine.peek(0x0A50) == 0);
  battery->load_save_ram(kept);
  machine.run(120);
  CHECK(machine.peek(0x0A50) == 42);
  CHECK(shows(machine, "BASIC"));
}

TEST_CASE("HX-20: option ROMs join the menu", "[hx20][local]") {
  const auto roms = cores::testing::kLocalData / "epsonsega/optroms";
  SECTION("SkiWriter") {
    TestMachine machine("hx20", "HX20");
    machine.insert_file("option", roms / "skiwriter_1983.bin");
    set_up(machine);
    INFO(screen(machine));
    CHECK(shows(machine, "3 "));
  }
  SECTION("Forth") {
    TestMachine machine("hx20", "HX20", {{"rom", std::string("1.0")}});
    machine.insert_file("option", roms / "forth.bin");
    set_up(machine);
    INFO(screen(machine));
    CHECK(shows(machine, "3 "));
  }
}

TEST_CASE("HX-20: a run replays from a savestate", "[hx20][local]") {
  for (const std::string model : {"HX20", "HX20E"}) {
    DYNAMIC_SECTION(model) {
      const bool european = model == "HX20E";
      TestMachine machine("hx20", model, {{"country", std::string(european ? "norway" : "usa")}});
      machine.insert("microcassette", blank_tape(), "blank.csw");
      start_basic(machine, european ? "Key [" : "Key @");
      cores::testing::check_replay(machine, 600, [](int frame) -> std::vector<std::string> {
        constexpr int kEvery = 12;
        // SOUND 10,20, then CTRL and PF2, which prints the screen, and PF1, which works the tape by hand.
        static const std::vector<std::vector<std::string>> kKeys = {
            {"Key S"}, {"Key O"}, {"Key U"},      {"Key N"},           {"Key D"}, {"Key 1"},
            {"Key 0"}, {"Key ,"}, {"Key 2"},      {"Key 0"},           {"Key Return"}, {},
            {},        {},        {"Key Ctrl"},   {"Key Ctrl", "Key PF2"}, {}, {}, {}, {},
            {},        {},        {},             {},                  {}, {"Key Ctrl"}, {"Key Ctrl", "Key PF1"}, {},
            {"Key PF1"},
        };
        const std::size_t step = static_cast<std::size_t>(frame / kEvery);
        const bool typed = step < kKeys.size() && frame % kEvery < 6;
        return typed ? kKeys[step] : std::vector<std::string>{};
      });
    }
  }
}

TEST_CASE("HX-20: Disk BASIC from the TF-20 (local)", "[hx20][tf20][local]") {
  const auto disk = cores::testing::kLocalData / "hx20/tf20/HX20BOOT.IMD";
  if (!std::filesystem::exists(disk)) {
    SKIP("the disk isn't in tests/data/local");
  }
  constexpr std::size_t kDiskSize = 40 * 2 * 16 * 256;
  TestMachine machine("hx20", "HX20", {{"drives", std::string("two_tf20")}});
  machine.insert_file("disk1", disk);
  machine.insert("disk2", std::vector<std::uint8_t>(kDiskSize, 0), "blank.img");
  machine.insert_file("disk3", disk); // the second unit starts from a system disk of its own
  machine.insert("disk4", std::vector<std::uint8_t>(kDiskSize, 0), "blank-d.img");
  set_up(machine);
  machine.press({"Key 2"}, kHold, kHold);
  const bool disk_basic = machine.run_until([&] { return shows(machine, "DISK BASIC V-1.0"); }, 600);
  INFO(screen(machine));
  REQUIRE(disk_basic);
  machine.run(120);
  type_line(machine, "FILES");
  CHECK(machine.run_until([&] { return shows(machine, "PROTECT  BIN"); }, 600));
  machine.run(60);

  type_line(machine, "FRMAT\"B:\"");
  machine.run(120);
  type_line(machine, "Y");
  machine.run(3000);
  CHECK_FALSE(shows(machine, "Error"));
  type_line(machine, "10 PRINT 6*7");
  type_line(machine, "SAVE\"B:SUM\"");
  machine.run(600);
  CHECK_FALSE(shows(machine, "Error"));
  type_line(machine, "NEW");
  machine.run(60);
  type_line(machine, "LOAD\"B:SUM\",R");
  machine.run(600);
  INFO(screen(machine));
  CHECK(shows(machine, ",R        42 "));
  const auto written = machine.session().core().service<emu::MediaBay>()->written(machine.slot("disk2"), 0);
  REQUIRE(written);
  REQUIRE(written->image.size() == kDiskSize);
  // the directory, after four tracks for the system
  constexpr std::size_t kDirectory = 4 * 2 * 16 * 256;
  CHECK(std::string(written->image.begin() + kDirectory + 1, written->image.begin() + kDirectory + 12) ==
        "SUM        ");

  type_line(machine, "FRMAT\"D:\"");
  machine.run(120);
  type_line(machine, "Y");
  machine.run(3000);
  type_line(machine, "SAVE\"D:SUM\"");
  machine.run(600);
  INFO(screen(machine));
  CHECK_FALSE(shows(machine, "Error"));
  const auto fourth = machine.session().core().service<emu::MediaBay>()->written(machine.slot("disk4"), 0);
  REQUIRE(fourth);
  REQUIRE(fourth->image.size() == kDiskSize);
  CHECK(std::string(fourth->image.begin() + kDirectory + 1, fourth->image.begin() + kDirectory + 12) == "SUM        ");

  type_line(machine, "NEW");
  cores::testing::check_replay(machine, 400, [](int frame) -> std::vector<std::string> {
    constexpr std::string_view kText = "FILES";
    const auto letter = static_cast<std::size_t>(frame / 10);
    if (frame % 10 >= 5 || letter > kText.size()) {
      return {};
    }
    return {letter == kText.size() ? "Key Return" : "Key " + std::string(1, kText[letter])};
  });
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Triumph-Adler alphaTronic PC: its models start in BASIC and calculate, tapes are saved and loaded, cartridges and
// disks start, and states replay.

#include "cores/alphatronic/tape_line.h"
#include "cores/shared/tests/test_machine.h"
#include "host/typing/typist.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::alphatronic::TapeLine;
using cores::testing::TestMachine;

constexpr int kStartFrames = 200;
constexpr int kDiskFrames = 1000;

// The text on the screen, 80 characters a row.
std::string screen(TestMachine& machine) {
  std::string text;
  for (int row = 0; row < 24; ++row) {
    for (int column = 0; column < 80; ++column) {
      const std::uint8_t value = machine.peek(static_cast<std::uint16_t>(row * 80 + column), "Picture");
      text += value >= 0x20 && value < 0x7F ? static_cast<char>(value) : ' ';
    }
    while (!text.empty() && text.back() == ' ') {
      text.pop_back();
    }
    text += '\n';
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) {
  const std::string now = screen(machine);
  INFO(now);
  return now.find(text) != std::string::npos;
}

// Types on the German or the American keys.
void type(TestMachine& machine, std::string_view text) {
  for (const char character : text) {
    if (character == '\n') {
      machine.press({"Key Return"});
    } else if (character == '"') {
      machine.press_shifted("Key Shift", "Key 2");
    } else if (character == '*') {
      machine.press({"Key Shift"}, 3, 0);
      machine.press({"Key Shift", "Key Keypad +"});
    } else {
      machine.type(std::string(1, static_cast<char>(std::toupper(static_cast<unsigned char>(character)))));
    }
  }
}

std::filesystem::path tosec(std::string_view set, const std::string& title, std::string_view extension) {
  return cores::testing::kLocalData / "z80eu/tosec-x" / ("Triumph-Adler Alphatronic PC - " + std::string(set)) / title /
         (title + "." + std::string(extension));
}
const std::string kGames = "Games (TOSEC-v2021-07-25)";
const std::string kSystem = "System (TOSEC-v2023-08-29)";

} // namespace

TEST_CASE("alphaTronic PC tape line: a character goes out and comes back", "[alphatronic]") {
  devices::I8251 sender;
  devices::I8251 receiver;
  for (devices::I8251* chip : {&sender, &receiver}) {
    chip->reset();
    chip->write_control(0xFE); // as the monitor sets it: 8 bits, even parity, two stop bits, 16 clocks a bit
    chip->write_control(0x37);
  }
  TapeLine out;
  TapeLine in;
  std::vector<std::uint8_t> received;
  const std::vector<std::uint8_t> sent = {0x00, 0xA5, 0xFF, 0x3C};
  std::size_t next = 0;
  constexpr int kLeader = 200;
  for (std::int64_t clock = 1; clock < 3000; ++clock) {
    if (clock > kLeader && next < sent.size() && (sender.status() & devices::I8251::kTransmitReady) != 0) {
      sender.write_data(sent[next]);
      ++next;
    }
    sender.run_to(clock);
    out.clock(sender);
    for (int step = 0; step < TapeLine::kStepsPerClock; ++step) {
      in.step(out.output());
    }
    in.clock(receiver);
    if (receiver.receive_ready()) {
      received.push_back(receiver.read_data());
    }
  }
  CHECK(received == sent);
}

TEST_CASE("alphaTronic PC: every model starts in BASIC and calculates", "[alphatronic]") {
  const auto calculates = [](const std::string& model, const TestMachine::Sync& sync) {
    TestMachine machine("alphatronic", model, sync);
    machine.run(kStartFrames);
    INFO(model);
    CHECK(shows(machine, "Microsoft"));
    type(machine, "print 6*7\n");
    machine.run(20);
    CHECK(shows(machine, "\n 42"));
    CHECK(machine.lit_pixels() > 200);
    const int cycles = model == "ntsc" ? 68834 : model == "bicom" ? 79492 : 79756;
    CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(4e6 / cycles));
  };
  SECTION("European") {
    calculates("pal", {});
  }
  SECTION("European, international keyboard") {
    calculates("pal", {{"keyboard", std::string("international")}});
  }
  SECTION("American") {
    calculates("ntsc", {});
  }
  SECTION("BiCom") {
    calculates("bicom", {});
  }
}

TEST_CASE("alphaTronic PC: controls", "[alphatronic]") {
  TestMachine german("alphatronic", "pal");
  cores::testing::check_controls(german);
  TestMachine american("alphatronic", "ntsc");
  cores::testing::check_controls(american);
}

TEST_CASE("alphaTronic PC: a program goes to tape and back", "[alphatronic]") {
  TestMachine machine("alphatronic", "pal");
  machine.run(kStartFrames);
  type(machine, "10 print \"hello\"\n");
  const auto blank = machine.session().core().service<emu::TapeDeckStatus>()->blank_tape();
  REQUIRE(blank.has_value());
  machine.insert("tape", blank->image, "blank.csw");
  machine.press({"Record Tape"});
  type(machine, "csave \"a\"\n");
  machine.run(500);
  machine.press({"Stop Tape"});
  const auto written = machine.session().core().service<emu::MediaBay>()->written(machine.slot("tape"), 0);
  REQUIRE(written.has_value());

  TestMachine second("alphatronic", "pal");
  second.run(kStartFrames);
  second.insert("tape", written->image, "a." + written->extension);
  type(second, "cload\n");
  second.press({"Play Tape"});
  second.run(300);
  type(second, "run\n");
  second.run(30);
  // the lines are of 40 characters, so it may stand anywhere in the 80 that are read together
  CHECK(shows(second, "hello"));
}

TEST_CASE("alphaTronic PC: a cartridge starts", "[alphatronic]") {
  TestMachine machine("alphatronic", "pal");
  machine.insert_file("cartridge", tosec(kGames, "Cross Chase (2021-05-13)(Caruso, Fabrizio)", "rom"));
  machine.press({"Reset"});
  machine.run(kStartFrames);
  CHECK_FALSE(shows(machine, "Microsoft"));
  CHECK(machine.lit_pixels() > 200);
}

TEST_CASE("alphaTronic PC: disks start", "[alphatronic]") {
  SECTION("CP/M") {
    TestMachine machine("alphatronic", "pal");
    machine.insert_file("disk1", tosec(kSystem, "56K CP-M v2.2-3.1 System Disk (1984)(Triumph-Adler)", "td0"));
    machine.press({"Reset"});
    machine.run(kDiskFrames);
    CHECK(shows(machine, "A>"));
  }
  SECTION("Disk BASIC") {
    TestMachine machine("alphatronic", "pal");
    machine.insert_file("disk1", tosec(kSystem, "Disk-Basic Ver. 5.26B (1984)(Microsoft)", "td0"));
    machine.press({"Reset"});
    machine.run(kDiskFrames);
    CHECK(shows(machine, "How many files"));
    type(machine, "\n");
    machine.run(200);
    CHECK(shows(machine, "5.26"));
  }
}

TEST_CASE("alphaTronic PC: CP/M prints on the serial line (local)", "[alphatronic][local][printer]") {
  const std::filesystem::path disk = tosec(kSystem, "56K CP-M v2.2-3.1 System Disk (1984)(Triumph-Adler)", "td0");
  if (!std::filesystem::exists(disk)) {
    SKIP("the alphaTronic PC ROMs or CP/M system disk are not in tests/data/local");
  }
  TestMachine machine("alphatronic", "pal");
  machine.insert_file("disk1", disk);
  machine.press({"Reset"});
  machine.run(kDiskFrames);
  REQUIRE(shows(machine, "A>"));
  const auto* printer = machine.session().core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  host::Typist typist(machine.session().core(), "alphatronic");
  typist.type("STAT LST:=UL1:\n~300{Ctrl+P}DIR\n~200");
  std::string paper;
  for (int frame = 0; frame < 3000 && typist.busy(); ++frame) {
    auto input = machine.session().make_input();
    typist.fill(input);
    machine.session().run_frame(input);
    for (const std::uint8_t character : printer->printed()) {
      paper += static_cast<char>(character & 0x7F);
    }
  }
  INFO(paper);
  CHECK(paper.find("COM") != std::string::npos);
}

TEST_CASE("alphaTronic PC: PIP takes a file from a computer on the serial port (local)",
          "[alphatronic][local][serial]") {
  const std::filesystem::path disk = tosec(kSystem, "56K CP-M v2.2-3.1 System Disk (1984)(Triumph-Adler)", "td0");
  if (!std::filesystem::exists(disk)) {
    SKIP("the alphaTronic PC ROMs or CP/M system disk are not in tests/data/local");
  }
  TestMachine machine("alphatronic", "pal");
  machine.insert_file("disk1", disk);
  machine.press({"Reset"});
  machine.run(kDiskFrames);
  REQUIRE(shows(machine, "A>"));
  std::string text;
  for (int line = 1; line <= 20; ++line) {
    text += "LINE " + std::to_string(line) + " CAME BY CABLE\n";
  }
  machine.insert("serial", std::vector<std::uint8_t>(text.begin(), text.end()), "cable.txt");
  machine.type_script("alphatronic", "PIP CON:=TTY:\n~1500");
  INFO(screen(machine));
  CHECK(shows(machine, "LINE 19 CAME BY CABLE"));
  CHECK(shows(machine, "LINE 20 CAME BY CABLE"));
}

TEST_CASE("alphaTronic PC: CP/M runs a lone .com, which is put on a disk", "[alphatronic][media]") {
  TestMachine machine("alphatronic", "pal");
  machine.insert_file("disk1", tosec(kSystem, "56K CP-M v2.2-3.1 System Disk (1984)(Triumph-Adler)", "td0"));
  // LD C,9 : LD DE,0109h : CALL 5 : RET, then the text
  std::vector<std::uint8_t> program{0x0E, 0x09, 0x11, 0x09, 0x01, 0xCD, 0x05, 0x00, 0xC9};
  for (const char letter : std::string_view("IT RUNS$")) {
    program.push_back(static_cast<std::uint8_t>(letter));
  }
  machine.insert("disk2", program, "game.com");
  machine.press({"Reset"});
  machine.run(kDiskFrames);
  type(machine, "b");
  machine.press_shifted("Key Shift", "Key ."); // a colon on the German keys
  type(machine, "game\n");
  machine.run(400);
  INFO(screen(machine));
  CHECK(shows(machine, "IT RUNS"));
}

TEST_CASE("alphaTronic PC: states replay", "[alphatronic]") {
  TestMachine machine("alphatronic", "pal");
  machine.insert_file("disk1", tosec(kSystem, "56K CP-M v2.2-3.1 System Disk (1984)(Triumph-Adler)", "td0"));
  machine.press({"Reset"});
  cores::testing::check_replay(machine, 600, [](int frame) -> std::vector<std::string> {
    if (frame % 40 < 5) {
      return {"Key D"};
    }
    return {};
  });
}

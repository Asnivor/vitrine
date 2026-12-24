// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Grundy NewBrain: its two processors' ROMs boot together and answer the keyboard, tapes load in real time and
// accelerated and are written, CP/M boots from disks, the benchmark takes as long as on the real machine, and states replay.

#include "cores/newbrain/expansion.h"
#include "cores/newbrain/line_display.h"
#include "cores/newbrain/picture.h"
#include "cores/newbrain/serial_printer.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace vitrine;
using cores::newbrain::Picture;
using cores::testing::TestMachine;

constexpr int kStartFrames = 500; // the power settles for 5.6 seconds before the ROM begins

// Types on the machine's keys. The COP420 looks at them 78 times a second, and must see a shift first.
void type(TestMachine& machine, std::string_view text) {
  static const std::map<char, std::string> kShifted = {{'"', "Key 2"}, {'#', "Key 3"}, {'<', "Key ,"}, {'^', "Key +"}};
  for (const char character : text) {
    const auto shifted = kShifted.find(character);
    if (shifted != kShifted.end()) {
      machine.press({"Key Shift"}, 7, 0);
      machine.press({"Key Shift", shifted->second}, 6, 0);
      machine.press({"Key Shift"}, 2, 6);
    } else if (character == '\n') {
      machine.press({"Key New Line"}, 6, 6);
    } else {
      const auto key = static_cast<char>(std::toupper(static_cast<unsigned char>(character)));
      machine.type(std::string(1, key), 6, 6);
    }
  }
}

// The text on the screen that the ROM opens, of 24 lines of 40 characters.
constexpr int kScreen = 0x0282;
constexpr int kPagedScreen = 0x0002; // the paged system's
std::string screen(TestMachine& machine, int first = kScreen) {
  std::string text;
  for (int row = 0; row < 24; ++row) {
    for (int column = 0; column < 40; ++column) {
      const int value = machine.peek(static_cast<std::uint16_t>(first + row * 64 + column), "RAM") & 0x7F;
      if (value == 0) {
        break;
      }
      text += value >= 0x20 ? static_cast<char>(value) : '.';
    }
    while (!text.empty() && text.back() == ' ') {
      text.pop_back();
    }
    text += '\n';
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text, int first = kScreen) {
  return screen(machine, first).find(text) != std::string::npos;
}

std::vector<std::uint8_t> block(const std::vector<std::uint8_t>& data, std::uint8_t kind) {
  std::vector<std::uint8_t> out = {0, static_cast<std::uint8_t>(data.size()), 0};
  out.insert(out.end(), data.begin(), data.end());
  out.push_back(kind);
  int sum = 0x3B;
  for (const std::uint8_t value : out) {
    sum += value;
  }
  out.push_back(static_cast<std::uint8_t>(sum & 0xFF));
  out.push_back(static_cast<std::uint8_t>(sum >> 8));
  out.insert(out.end(), 9, std::uint8_t{0});
  return out;
}
// 10 PRINT "hello", as the machine saves it.
std::vector<std::uint8_t> hello_tape() {
  auto tape = block({'h', 'i'}, 0x81);
  const auto program =
      block({0x0D, 0x04, 0x0D, '"', 'o', 'l', 'l', 'e', 'h', '"', ' ', 0x83, ' ', '0', '1', 0x0D}, 0x41);
  tape.insert(tape.end(), program.begin(), program.end());
  return tape;
}

emu::TapeDeckStatus& deck(TestMachine& machine) {
  auto* status = machine.session().core().service<emu::TapeDeckStatus>();
  REQUIRE(status != nullptr);
  return *status;
}

std::vector<std::uint8_t> game() {
  const auto folder = cores::testing::kLocalData / "newbrain/tosec/Grundy NewBrain - Games (TOSEC-v2021-07-25)" /
                      "Cross Chase (2021-05-13)(Caruso, Fabrizio)";
  if (!std::filesystem::exists(folder / "newbrain.bas")) {
    SKIP("Local software is missing: " << folder.string());
  }
  auto tape = cores::testing::read_file(folder / "newbrain.bas");
  const auto data = cores::testing::read_file(folder / "newbrain.dat");
  tape.insert(tape.end(), data.begin(), data.end());
  return tape;
}

} // namespace

TEST_CASE("NewBrain picture: zeros end the rows and begin the graphics", "[newbrain]") {
  // every line of every character is its code, so the dots tell what was read
  std::vector<std::uint8_t> characters(Picture::kCharacterRomSize);
  for (std::size_t at = 0; at < characters.size(); ++at) {
    characters[at] = static_cast<std::uint8_t>(at & 0x7E);
  }
  std::vector<std::uint8_t> ram(0x8000);
  ram[0x102] = 0x42;
  ram[0x103] = 0x44;
  ram[0x105] = 0x20; // after the zero that ends the row
  ram[0x106] = 0x20;
  // the second row: three zeros, and then graphics
  ram[0x145] = 0x01;
  Picture picture(characters);
  std::vector<std::uint32_t> dots(Picture::kDots);
  const std::span<std::uint32_t, Picture::kDots> line(dots);
  constexpr std::uint32_t kLit = 0xFFFFFFFF;

  picture.begin(0x102);
  for (int count = 0; count < 10; ++count) {
    INFO(count);
    // two characters, the zero, and two more while it goes through
    CHECK(picture.draw_line(ram, 0, line) == 5);
  }
  CHECK(std::ranges::count(dots, kLit) == 0); // the last lines hold only the tails, and these characters have none

  CHECK(picture.draw_line(ram, 0, line) == 40);
  CHECK(dots[2 * 16] != kLit);
  CHECK(dots[3 * 16] == kLit); // the lowest bit is the leftmost dot, two wide
  CHECK(dots[3 * 16 + 1] == kLit);
  CHECK(std::ranges::count(dots, kLit) == 2);
  // the graphics go on where the first line of them ended
  ram[0x142 + 40] = 0x80;
  CHECK(picture.draw_line(ram, 0, line) == 40);
  CHECK(dots[14] == kLit);
  CHECK(std::ranges::count(dots, kLit) == 2);
}

TEST_CASE("NewBrain display characters go dark when they aren't lit again", "[newbrain]") {
  using cores::newbrain::LineDisplay;
  LineDisplay display;
  std::vector<std::uint32_t> window(static_cast<std::size_t>(LineDisplay::kWidth) * LineDisplay::kLines);
  const auto colours = [&](std::int64_t now) {
    std::ranges::fill(window, 0u);
    display.draw(now, window.data(), LineDisplay::kWidth);
    std::map<std::uint32_t, int> out;
    for (const std::uint32_t colour : window) {
      ++out[colour];
    }
    return out;
  };
  display.light(3, 0xFFFF, 1000);
  CHECK(colours(2000).size() == 3);
  CHECK(colours(1'000'000).size() == 2);
}

TEST_CASE("NewBrain serial printer reads what the ROM sends", "[newbrain]") {
  cores::newbrain::SerialPrinter printer;
  constexpr int kBit = 416;
  printer.set_bit_length(kBit);
  std::int64_t now = 0;
  printer.line(true, now);
  for (const int value : {0x55, 0x41}) {
    now += 5000;
    printer.line(false, now);
    for (int bit = 0; bit < 8; ++bit) {
      now += kBit;
      printer.line(((value >> bit) & 1) != 0, now);
    }
    now += kBit;
    printer.line(true, now);
  }
  printer.catch_up(now + 1000);
  const auto printed = printer.printed();
  REQUIRE(printed.size() == 2);
  CHECK(printed[0] == 0x55);
  CHECK(printed[1] == 0x41);
}

TEST_CASE("NewBrain models boot and calculate (local)", "[newbrain][local]") {
  for (const char* model : {"a", "ad"}) {
    DYNAMIC_SECTION("model " << model) {
      TestMachine machine("newbrain", model);
      CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(50.08).epsilon(0.001));
      CHECK(machine.session().core().video().height == (std::string_view(model) == "ad" ? 332 : 288));
      machine.run(kStartFrames);
      INFO(screen(machine));
      CHECK(shows(machine, "NEWBRAIN BASIC"));
      type(machine, "print 6*7\n");
      machine.run(40);
      INFO(screen(machine));
      CHECK(shows(machine, " 42"));
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("NewBrain ROM versions boot (local)", "[newbrain][local]") {
  for (const char* rom : {"1", "1.9", "1.91", "series2", "2.0"}) {
    DYNAMIC_SECTION("ROM " << rom) {
      TestMachine machine("newbrain", "ad", {{"rom", std::string(rom)}});
      machine.run(kStartFrames);
      CHECK(machine.lit_pixels() > 500);
      type(machine, "poke 30000,6*7\n");
      machine.run(40);
      INFO(screen(machine));
      CHECK(machine.peek(30000) == 42);
    }
  }
}

TEST_CASE("NewBrain's benchmark takes as long as on the real machine (local)", "[newbrain][local]") {
  // Measured by the NewBrain's users at 6.98 to 7.2 seconds with text on the screen, 7.3 with the program listed. The
  // picture takes a sixth of the processor's time; without it the program needs 6.0.
  TestMachine machine("newbrain", "ad");
  machine.run(kStartFrames);
  type(machine, "300 call62383\n400 k=0\n500 k=k+1\n530 a=k^2\n540 b=log(k)\n550 c=sin(k)\n600 if k<100 then500\n"
                "700 call62399,ms\n750 print \"ms\";ms\nrun\n");
  machine.run(400);
  const std::string text = screen(machine);
  INFO(text);
  const auto at = text.rfind("\nms");
  REQUIRE(at != std::string::npos);
  const int ticks = std::stoi(text.substr(at + 3));
  CHECK(ticks >= 345);
  CHECK(ticks <= 370);
}

TEST_CASE("NewBrain tapes load, accelerated or not (local)", "[newbrain][local]") {
  std::uint64_t frames[2] = {};
  for (const bool accelerate : {false, true}) {
    INFO((accelerate ? "accelerated" : "in real time"));
    TestMachine machine("newbrain", "ad", {{"accelerate", accelerate}});
    machine.run(kStartFrames);
    machine.insert("tape", hello_tape(), "hello.bas");
    machine.press({"Play Tape"}, 1, 0);
    CHECK_FALSE(deck(machine).playing()); // the motor waits for the COP420
    type(machine, "load\n");
    const auto start = machine.session().core().counters().frame;
    REQUIRE(machine.run_until([&] { return deck(machine).playing(); }, 100));
    // the machine stops the tape between the blocks for a moment
    int stopped = 0;
    REQUIRE(machine.run_until(
        [&] {
          stopped = deck(machine).playing() ? 0 : stopped + 1;
          return stopped > 50;
        },
        1500));
    frames[accelerate ? 1 : 0] = machine.session().core().counters().frame - start;
    machine.run(60);
    type(machine, "list\n");
    machine.run(60);
    INFO(screen(machine));
    CHECK(shows(machine, "10 PRINT \"hello\""));
  }
  CHECK(frames[1] * 2 < frames[0]);
}

TEST_CASE("NewBrain programs are saved and load again (local)", "[newbrain][local]") {
  TestMachine machine("newbrain", "ad");
  machine.run(kStartFrames);
  type(machine, "10 print \"saved\"\n");
  machine.press({"Record Tape"}, 1, 0);
  type(machine, "save\n");
  machine.run(600);
  machine.press({"Stop Tape"}, 1, 5);
  machine.press({"Rewind Tape"}, 1, 1);
  type(machine, "new\n");
  machine.press({"Play Tape"}, 1, 0);
  type(machine, "load\n");
  machine.run(200);
  type(machine, "list\n");
  machine.run(60);
  INFO(screen(machine));
  CHECK(shows(machine, "10 PRINT \"saved\""));
}

TEST_CASE("NewBrain's second cassette is the ROM's device 2 (local)", "[newbrain][local]") {
  TestMachine machine("newbrain", "ad");
  machine.run(kStartFrames);
  machine.insert("tape2", hello_tape(), "hello.bas");
  machine.press({"Play Tape 2"}, 1, 0);
  type(machine, "open#5,2,\"hi\"\n");
  const auto* light = machine.session().core().service<emu::DriveLight>();
  REQUIRE(light != nullptr);
  REQUIRE(machine.run_until([&] { return light->light_on(); }, 100));
  CHECK(light->light_label() == "Tape 2");
  CHECK(machine.run_until([&] { return !light->light_on(); }, 200)); // it has read the block with the name
  machine.run(40);
  INFO(screen(machine));
  CHECK_FALSE(shows(machine, "ERROR"));
}

TEST_CASE("NewBrain prints (local)", "[newbrain][local]") {
  TestMachine machine("newbrain", "ad");
  machine.run(kStartFrames);
  type(machine, "10 open#1,8\n20 print#1,\"hello\"\n30 end\nrun");
  auto* printer = machine.session().core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  std::string printed;
  const auto new_line = machine.session().controller().find_button("Key New Line");
  REQUIRE(new_line.has_value());
  for (int frame = 0; frame < 100; ++frame) {
    auto input = machine.session().make_input();
    input.set_pressed(*new_line, frame < 6); // the printing may be over before the key is up
    machine.session().run_frame(input);
    const auto bytes = printer->printed();
    printed.append(bytes.begin(), bytes.end());
  }
  INFO(screen(machine));
  CHECK(printed.starts_with("hello"));
}

TEST_CASE("Cross Chase loads and plays on the NewBrain (local)", "[newbrain][local]") {
  const auto tape = game();
  TestMachine machine("newbrain", "ad");
  machine.run(kStartFrames);
  machine.insert("tape", tape, "crosschase.bas");
  machine.press({"Play Tape"}, 1, 0);
  type(machine, "load\n");
  machine.run(200);
  type(machine, "run\n");
  REQUIRE(machine.run_until([&] { return shows(machine, "Press key") || shows(machine, "PRESS KEY"); }, 3000));
}

TEST_CASE("NewBrain programs from a disk's files load and run (local)", "[newbrain][local]") {
  const auto file = cores::testing::kLocalData / "newbrain/newbrainemu/hat-tetris-zot/TETRIS.NBB";
  if (!std::filesystem::exists(file)) {
    SKIP("Local software is missing: " << file.string());
  }
  TestMachine machine("newbrain", "ad");
  machine.insert_file("tape", file);
  machine.run(kStartFrames);
  machine.press({"Play Tape"}, 1, 0);
  type(machine, "load\n");
  machine.run(1900);
  CHECK(shows(machine, "TETRIS"));
  type(machine, "run\n");
  machine.run(600);
  // the title is drawn large; the display's window alone is 36608
  CHECK(machine.lit_pixels() > 50'000);
}

TEST_CASE("NewBrain's expansion maps its pages", "[newbrain]") {
  using cores::newbrain::Expansion;
  Expansion expansion;
  expansion.power_on();
  CHECK(expansion.find(0x2001).memory == Expansion::Memory::MachineRam);
  CHECK(expansion.find(0x2001).at == 0x2001);
  CHECK(expansion.find(0x8000).memory == Expansion::Memory::Rom);
  CHECK(expansion.find(0x8000).at == 0x4000);
  CHECK(expansion.find(0xE003).memory == Expansion::Memory::MachineRom);
  CHECK(expansion.find(0xE003).at == 0x4003);
  // the RAM's page 3 at &4000 in the second set: registers are chosen by A15 to A12
  expansion.write_control(0x05);
  CHECK(expansion.find(0x4010).memory == Expansion::Memory::Nothing);
  expansion.write_page(0x5002, 0x64); // &1B inverted
  CHECK(expansion.find(0x4010).memory == Expansion::Memory::Ram);
  CHECK(expansion.find(0x4010).at == 0x6010);
  expansion.write_control(0x01);
  CHECK(expansion.find(0x4010).memory == Expansion::Memory::Nothing);
  expansion.reset();
  CHECK(expansion.find(0x4010).memory == Expansion::Memory::MachineRam);
}

TEST_CASE("NewBrain's expansion starts the paged system and gives BASIC its memory (local)", "[newbrain][local]") {
  const auto rom = cores::testing::kLocalData / "firmware/newbrain/e417-2.rom";
  if (!std::filesystem::exists(rom)) {
    SKIP("The expansion's ROMs are missing: " << rom.string());
  }
  TestMachine machine("newbrain", "ad", {{"expansion", true}});
  machine.run(kStartFrames);
  INFO(screen(machine, kPagedScreen));
  CHECK(shows(machine, "NewBrain paged system main menu", kPagedScreen));
  type(machine, "\n");
  machine.run(200);
  CHECK(shows(machine, "NEWBRAIN BASIC", kPagedScreen));
  type(machine, "print free\n");
  machine.run(100);
  INFO(screen(machine, kPagedScreen));
  CHECK(shows(machine, "40881", kPagedScreen)); // without the expansion it is under 30000
  cores::testing::check_replay(machine, 60, [](int frame) -> std::vector<std::string> {
    return frame % 12 < 6 ? std::vector<std::string>{"Key A"} : std::vector<std::string>{};
  });
}

TEST_CASE("NewBrain boots CP/M from its disks, and writes them (local)", "[newbrain][local]") {
  const auto rom = cores::testing::kLocalData / "firmware/newbrain/d413-2.rom";
  const auto disks = cores::testing::kLocalData / "newbrain/site/boot";
  if (!std::filesystem::exists(rom) || !std::filesystem::exists(disks)) {
    SKIP("The disk controller's ROMs or CP/M disks are missing: " << rom.string());
  }
  constexpr int kCpmScreen = 0x0004; // rows of 80 characters, 128 bytes apart
  const auto text = [](TestMachine& machine) {
    std::string out;
    for (int row = 0; row < 24; ++row) {
      for (int column = 0; column < 80; ++column) {
        const int value = machine.peek(static_cast<std::uint16_t>(kCpmScreen + row * 128 + column), "RAM") & 0x7F;
        out += value >= 0x20 ? static_cast<char>(value) : ' ';
      }
      out += '\n';
    }
    return out;
  };
  const auto start = [&](const std::string& tracks, const std::string& disk) {
    TestMachine machine("newbrain", "ad", {{"disks", tracks}});
    machine.insert_file("disk1", disks / disk);
    machine.run(kStartFrames);
    machine.press({"Key Down"}, 6, 10);
    machine.press({"Key Down"}, 6, 10);
    machine.press({"Key New Line"}, 6, 0);
    machine.run(700);
    return machine;
  };

  SECTION("disks of 200K and 800K") {
    const auto [tracks, disk] = GENERATE(std::pair{"40", "SSDD200K.TD0"}, std::pair{"80", "DSDD800K.TD0"});
    auto machine = start(tracks, disk);
    CHECK(text(machine).find("NewBrain CP/M Version 2.2") != std::string::npos);
    type(machine, "dir\n");
    machine.run(200);
    INFO(text(machine));
    CHECK(text(machine).find("CONFIGUR.COM") != std::string::npos);
  }
  SECTION("a file is copied on a disk of 400K, and a run replays") {
    auto machine = start("40", "DSDD400K.TD0");
    type(machine, "pip x.com=stat.com\n");
    cores::testing::check_replay(machine, 300, [](int) { return std::vector<std::string>{}; });
    machine.run(300);
    type(machine, "stat x.com\n");
    machine.run(300);
    INFO(text(machine));
    CHECK(text(machine).find("42     6k    1 R/W A:X.COM") != std::string::npos);
  }
}

TEST_CASE("NewBrain states round-trip and replay (local)", "[newbrain][local]") {
  TestMachine machine("newbrain", "ad");
  machine.insert("tape", hello_tape(), "hello.bas");
  machine.run(kStartFrames);
  machine.press({"Play Tape"}, 1, 0);
  type(machine, "load");
  cores::testing::check_replay(machine, 300, [](int frame) -> std::vector<std::string> {
    if (frame >= 5 && frame < 11) {
      return {"Key New Line"};
    }
    if (frame >= 220 && frame % 12 < 6) {
      return {"Key A"};
    }
    return {};
  });
}

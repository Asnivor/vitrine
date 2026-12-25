// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Laser 350, 500 and 700: they boot and answer every key, tapes and programs load in real time and accelerated, a
// program is saved to tape and to disk and comes back, CP/M and VT-DOS start, the joysticks and the printer work, and
// states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kSoftware = cores::testing::kLocalData / "asia/laser500";
constexpr int kBoot = 150;
constexpr int kDiskBoot = 2500;

void type(TestMachine& machine, std::string_view text) {
  constexpr std::string_view kShifted = "!@#$%^&*()_+:\"~?><|}{";
  constexpr std::string_view kKeys = "1234567890-=;'`/.,\\][";
  for (const char character : text) {
    const auto shifted = kShifted.find(character);
    if (shifted != std::string_view::npos) {
      machine.press_shifted("Key Shift", std::string("Key ") + kKeys[shifted]);
    } else if (character == '\n') {
      machine.press({"Key Return"});
    } else {
      machine.type(std::string(1, static_cast<char>(std::toupper(static_cast<unsigned char>(character)))));
    }
  }
}

// The screen's 24 rows, as 80 columns or as 40 with a colour behind each character.
std::string screen(TestMachine& machine, bool wide) {
  constexpr std::size_t kText = 0x3800;
  std::string text;
  for (std::size_t row = 0; row < 24; ++row) {
    for (std::size_t column = 0; column < 80; column += wide ? 2 : 1) {
      const std::size_t at = kText + ((row & 7) << 8) + (row >> 3) * 80 + column;
      const char character = static_cast<char>(machine.peek(static_cast<std::uint16_t>(at), "Video RAM") & 0x7F);
      text += character < ' ' ? ' ' : character;
    }
    while (!text.empty() && text.back() == ' ') {
      text.pop_back();
    }
    text += '\n';
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) {
  return screen(machine, true).find(text) != std::string::npos ||
         screen(machine, false).find(text) != std::string::npos;
}
bool wait_for(TestMachine& machine, std::string_view text, int frames) {
  for (int frame = 0; frame < frames; frame += 25) {
    if (shows(machine, text)) {
      return true;
    }
    machine.run(25);
  }
  return shows(machine, text);
}

bool tape_runs(TestMachine& machine) { return machine.session().core().service<emu::TapeDeckStatus>()->playing(); }

// Gives the command, presses Play and waits for the tape's end. How many frames it ran.
int load(TestMachine& machine, std::string_view command) {
  type(machine, command);
  machine.press({"Play Tape"});
  int frames = 0;
  while (frames < 60000 && tape_runs(machine)) {
    machine.run(1);
    ++frames;
  }
  machine.run(60);
  return frames;
}

int different_colours(TestMachine& machine) {
  const auto video = machine.session().core().video();
  std::vector<std::uint32_t> found;
  for (int y = 0; y < video.height; ++y) {
    for (const std::uint32_t pixel : video.row(y)) {
      if (std::find(found.begin(), found.end(), pixel) == found.end()) {
        found.push_back(pixel);
      }
    }
  }
  return static_cast<int>(found.size());
}

} // namespace

TEST_CASE("Laser 350, 500 and 700 boot and calculate (local)", "[laser500][local]") {
  for (const char* model : {"laser-350", "laser-500", "laser-700"}) {
    INFO(model);
    TestMachine machine("laser500", model);
    CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(50.178).epsilon(0.0001));
    machine.run(kBoot);
    INFO(screen(machine, true));
    CHECK(shows(machine, "BASIC V3.0"));
    CHECK(shows(machine, "Ready"));
    type(machine, "PRINT 6*7;INP(0)\n");
    machine.run(10);
    CHECK(shows(machine, " 42  254"));
    CHECK(different_colours(machine) == 3); // the border's, the paper's and the ink's
    cores::testing::check_controls(machine);
  }
}

TEST_CASE("Laser 500 keys give their characters (local)", "[laser500][local]") {
  TestMachine machine("laser500", "laser-500");
  machine.run(kBoot);
  constexpr std::array<std::string_view, 3> kLines = {"1234567890-=\\[];'`,./", "!@#$%^&*()_+|{}:\"~<>?",
                                                      "QWERTYUIOPASDFGHJKLZXCVBNM"};
  for (const std::string_view line : kLines) {
    type(machine, line);
    machine.run(5);
    INFO(screen(machine, true));
    CHECK(shows(machine, line));
    machine.press({"Key Return"});
    machine.run(20);
  }
  machine.press({"Key Caps Lock"}); // it starts in capitals
  type(machine, "qwerty");
  machine.run(5);
  CHECK(shows(machine, "qwerty"));
  machine.press({"Key Return"});
  machine.press({"Key Reset"});
  machine.run(30);
  type(machine, "print 3*5\n");
  machine.run(10);
  CHECK(shows(machine, " 15"));
}

TEST_CASE("Laser 500 with other countries' keys (local)", "[laser500][local]") {
  TestMachine machine("laser500", "laser-500", {{"keyboard", std::string("french")}});
  machine.run(kBoot);
  type(machine, "QWA");
  machine.run(5);
  INFO(screen(machine, true));
  CHECK(shows(machine, "AZQ"));
}

TEST_CASE("Laser 500 tapes load the same in real time and accelerated (local)", "[laser500][local]") {
  std::vector<std::uint8_t> first;
  int real_time = 0;
  for (const bool accelerate : {false, true}) {
    TestMachine machine("laser500", "laser-500", {{"accelerate", accelerate}});
    machine.run(kBoot);
    machine.insert_file("tape", kSoftware / "wav/ROM_CRC.wav");
    const int frames = load(machine, "CLOAD\n");
    INFO(screen(machine, true));
    CHECK(shows(machine, "Ready"));
    const auto memory = machine.memory(0x8995, 0x2000);
    if (!accelerate) {
      first = memory;
      real_time = frames;
      CHECK(first != std::vector<std::uint8_t>(first.size()));
    } else {
      CHECK(memory == first);
      CHECK(frames * 3 < real_time);
    }
    type(machine, "RUN\n");
    CHECK(wait_for(machine, "ROM IS OK", 1500));
  }
}

TEST_CASE("Laser 500 programs from memory run (local)", "[laser500][local]") {
  for (const char* file : {"cross_chase.bin", "haunted_house.bin", "mariel.bin"}) {
    INFO(file);
    TestMachine machine("laser500", "laser-500");
    machine.run(kBoot);
    machine.insert_file("tape", kSoftware / "bin" / file);
    load(machine, "CLOAD\n");
    CHECK(shows(machine, "LOADING B:"));
    type(machine, "RUN\n");
    machine.run(300);
    CHECK_FALSE(shows(machine, "BASIC V3.0"));
    CHECK_FALSE(shows(machine, "rror"));
    CHECK(machine.lit_pixels() > 500);
  }
}

TEST_CASE("Laser 500 saves a program to tape and loads it back (local)", "[laser500][local]") {
  TestMachine machine("laser500", "laser-500");
  machine.run(kBoot);
  type(machine, "10 PRINT 1234*2\n");
  machine.press({"Record Tape"});
  type(machine, "CSAVE\"A\"\n");
  machine.run(700);
  machine.press({"Stop Tape"});
  machine.press({"Rewind Tape"});
  type(machine, "NEW\nCLS\n");
  load(machine, "CLOAD\n");
  type(machine, "RUN\n");
  machine.run(20);
  INFO(screen(machine, true));
  CHECK(shows(machine, " 2468"));
}

TEST_CASE("Laser 500 disks start CP/M and VT-DOS (local)", "[laser500][local]") {
  struct Disk {
    const char* file;
    const char* prompt;
  };
  for (const Disk disk : {Disk{"fd004.nic", "A>"}, Disk{"fd005.nic", "DOS BASIC V1.1"}, Disk{"fd017.nic", "LOGO"}}) {
    INFO(disk.file);
    TestMachine machine("laser500", "laser-700");
    machine.insert_file("disk1", kSoftware / "disks" / disk.file);
    const bool started = wait_for(machine, disk.prompt, kDiskBoot);
    INFO(screen(machine, true) << screen(machine, false));
    CHECK(started);
  }
}

TEST_CASE("Laser 500 without a disk (local)", "[laser500][local]") {
  TestMachine machine("laser500", "laser-700", {{"disks", std::string("on")}});
  machine.run(300);
  CHECK(shows(machine, "BASIC V3.0"));
  CHECK_FALSE(shows(machine, "Ready")); // it waits for one
}

TEST_CASE("Laser 500 saves to a disk and formats one (local)", "[laser500][local]") {
  TestMachine machine("laser500", "laser-500");
  const auto path = kSoftware / "disks/fd005.nic";
  machine.insert_file("disk1", path);
  REQUIRE(wait_for(machine, "Ready", kDiskBoot));
  type(machine, "10 PRINT 1234*2\nSAVE \"ZZ\"\n");
  machine.run(600);
  type(machine, "NEW\nCLS\nLOAD \"ZZ\"\n");
  machine.run(400);
  type(machine, "RUN\n");
  machine.run(20);
  INFO(screen(machine, true));
  CHECK(shows(machine, " 2468"));

  // what was written, put in again
  auto& bay = *machine.session().core().service<emu::MediaBay>();
  const auto written = bay.written(machine.slot("disk1"), 0);
  REQUIRE(written.has_value());
  CHECK(written->extension == "nic");
  TestMachine second("laser500", "laser-500");
  second.insert("disk1", written->image, "written.nic");
  REQUIRE(wait_for(second, "Ready", kDiskBoot));
  type(second, "LOAD \"ZZ\"\n");
  second.run(400);
  type(second, "RUN\n");
  second.run(20);
  CHECK(shows(second, " 2468"));

  type(second, "CLS\nINIT\n");
  second.run(4000);
  CHECK(shows(second, "Ready"));
  type(second, "CLS\nDIR\n");
  second.run(300);
  CHECK(shows(second, "Ready"));
  CHECK_FALSE(shows(second, "ERROR"));
  CHECK_FALSE(shows(second, "ZZ"));
}

TEST_CASE("Laser 500 joysticks and printer (local)", "[laser500][local]") {
  TestMachine machine("laser500", "laser-500");
  machine.run(kBoot);
  struct Contact {
    const char* control;
    const char* values;
  };
  type(machine, "10 PRINT JOY(0);JOY(1);JOY(2);JOY(3);JOY(4);JOY(5):GOTO 10\nRUN\n");
  for (const Contact contact : {Contact{"P1 Up", " 1  0  0  0  0  0"}, Contact{"P1 Right", " 3  0  0  0  0  0"},
                                Contact{"P1 Down", " 5  0  0  0  0  0"}, Contact{"P1 Left", " 7  0  0  0  0  0"},
                                Contact{"P1 Fire", " 0  1  0  0  0  0"}, Contact{"P1 Fire 2", " 0  0  1  0  0  0"},
                                Contact{"P2 Up", " 0  0  0  1  0  0"}, Contact{"P2 Fire", " 0  0  0  0  1  0"},
                                Contact{"P2 Fire 2", " 0  0  0  0  0  1"}}) {
    INFO(contact.control);
    machine.press({contact.control}, 60, 0);
    CHECK(shows(machine, contact.values));
    machine.run(60);
  }

  TestMachine printer("laser500", "laser-500");
  printer.run(kBoot);
  type(printer, "LPRINT \"HI\"");
  auto enter = printer.session().make_input();
  enter.set_pressed(*printer.session().controller().find_button("Key Return"), true);
  const auto idle = printer.session().make_input();
  std::string printed;
  for (int frame = 0; frame < 30; ++frame) {
    printer.session().run_frame(frame < 4 ? enter : idle);
    const auto bytes = printer.session().core().service<emu::Printer>()->printed();
    printed.append(bytes.begin(), bytes.end());
  }
  CHECK(printed.starts_with("HI"));
}

TEST_CASE("Laser 500 states replay (local)", "[laser500][local]") {
  TestMachine tape("laser500", "laser-500");
  tape.run(kBoot);
  tape.insert_file("tape", kSoftware / "wav/htron_laser500.wav");
  type(tape, "CLOAD\n");
  tape.press({"Play Tape"});
  cores::testing::check_replay(tape, 200, [](int frame) {
    return frame % 40 < 4 ? std::vector<std::string>{"Key A", "P1 Fire"} : std::vector<std::string>{};
  });

  TestMachine disk("laser500", "laser-700");
  disk.insert_file("disk1", kSoftware / "disks/fd005.nic");
  REQUIRE(wait_for(disk, "Ready", kDiskBoot));
  type(disk, "10 PRINT 1\nSAVE \"YY\"\n");
  cores::testing::check_replay(disk, 200, [](int) { return std::vector<std::string>{}; });
}

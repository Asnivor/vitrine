// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The HP-85 with HP's ROMs: BASIC at the keyboard, a program stored on a blank cartridge and loaded back, a ROM in
// the drawer, the printer's paper, and a run played twice.

#include "cores/shared/tests/test_machine.h"
#include "devices/storage/tape/formats/hti/hti_tape.h"
#include "host/typing/typist.h"
#include "media/filesystems/filing_system.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::check_controls;
using cores::testing::check_replay;
using cores::testing::kLocalData;
using cores::testing::TestMachine;

const std::filesystem::path kDrawerRoms = kLocalData / "hp80/roms85";
constexpr int kStartFrames = 240; // the ROM's own tests at power-on, and its look for a cartridge
// The HP-86B asks the disk unit for a program to start, more than once, before it listens to its keys.
constexpr int kStartFrames86 = 900;

// The lines that the picture shows (the HP-86B's 24 of 80; the HP-85's sixteen of 32 come round again).
std::string screen(TestMachine& machine) {
  std::string text;
  for (std::uint16_t at = 0; at < 1920; ++at) {
    const auto character = static_cast<char>(machine.peek(at, "Screen text") & 0x7F);
    text += character >= ' ' && character < 0x7F ? character : ' ';
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

// Types, and gives back everything the printer put on its paper meanwhile. The keyboard chip holds one key: what is
// typed while BASIC takes a line in is lost, as on the machine, so each line is given a third of a second.
std::string type(TestMachine& machine, std::string_view script, int after = 60) {
  auto& session = machine.session();
  host::Typist typist(session.core(), "hp85");
  std::string paced;
  for (const char character : script) {
    paced += character;
    if (character == '\n') {
      paced += "~20{}";
    }
  }
  typist.type(paced);
  std::string paper;
  const auto* printer = session.core().service<emu::Printer>();
  for (int frame = 0; typist.busy() || frame < after; frame += typist.busy() ? 0 : 1) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
    if (printer != nullptr) {
      const auto printed = printer->printed();
      paper.append(printed.begin(), printed.end());
    }
  }
  return paper;
}
// Types and waits until the screen shows the words.
bool answers(TestMachine& machine, std::string_view script, std::string_view words, int frames = 300) {
  type(machine, script, 0);
  const bool shown = machine.run_until([&] { return shows(machine, words); }, frames);
  machine.run(40); // a key pressed while a program runs stops it: let it end
  return shown;
}

// Lets the tape run until it has stood still for two and a half seconds.
bool tape_done(TestMachine& machine, int frames) {
  auto* light = machine.session().core().service<emu::DriveLight>();
  REQUIRE(light != nullptr);
  if (!machine.run_until([&] { return light->light_on(); }, 600)) {
    return false;
  }
  int still = 0;
  for (int frame = 0; frame < frames && still < 150; ++frame) {
    machine.run(1);
    still = light->light_on() ? 0 : still + 1;
  }
  return still >= 150;
}

// The disk unit answers at once (it has no motor to wait for), so a command may be over before the light is looked
// at: its time is given whole, and then the drive must be still.
bool disk_done(TestMachine& machine, int frames) {
  machine.run(frames);
  auto* light = machine.session().core().service<emu::DriveLight>();
  REQUIRE(light != nullptr);
  return !light->light_on();
}

// The last bytes on the HP-IB cable, for a failure's report: "c" before a command, "<" before a byte that the
// disk unit sent, "." after a message's last.
std::string hpib_log(TestMachine& machine, std::uint32_t most = 160) {
  static constexpr char kDigits[] = "0123456789ABCDEF";
  std::uint32_t count = 0;
  for (std::uint16_t byte = 0; byte < 4; ++byte) {
    count |= static_cast<std::uint32_t>(machine.peek(byte, "HP-IB log")) << (8 * byte);
  }
  std::string text = std::to_string(count) + " bytes;";
  for (std::uint32_t index = count > most ? count - most : 0; index < count; ++index) {
    const auto at = static_cast<std::uint16_t>(4 + 2 * (index % 512));
    const std::uint8_t byte = machine.peek(at, "HP-IB log");
    const std::uint8_t flags = machine.peek(static_cast<std::uint16_t>(at + 1), "HP-IB log");
    text += ' ';
    text += (flags & 8) != 0 ? "p" : (flags & 1) != 0 ? "c" : (flags & 4) != 0 ? "<" : "";
    text += kDigits[byte >> 4];
    text += kDigits[byte & 15];
    text += (flags & 2) != 0 ? "." : "";
  }
  return text;
}

} // namespace

TEST_CASE("HP-85: BASIC answers at the keyboard and runs a program", "[hp85][local]") {
  TestMachine machine("hp85", "hp85");
  check_controls(machine);
  machine.run(kStartFrames);
  CHECK(answers(machine, "DISP 6*7\n", " 42 "));
  CHECK(answers(machine, "10 FOR I=1 TO 3\n20 DISP \"N=\";I*I\n30 NEXT I\nRUN\n", "N= 9"));
  INFO(screen(machine));
  CHECK(shows(machine, "N= 4"));
  // small letters come with Shift
  CHECK(answers(machine, "DISP \"{Shift+A}{Shift+B}C\"\n", "abC"));
}

// The extended memory controller's 32K is a disk of its own (":D000"), ready at power-on.
TEST_CASE("HP-85B: a program on its electronic disk", "[hp85][local]") {
  TestMachine machine("hp85", "hp85b");
  check_controls(machine);
  machine.run(kStartFrames);
  CHECK(answers(machine, "DISP 6*7\n", " 42 "));
  type(machine, "10 DISP \"FROM ED\"\n20 END\nSTORE \"T:D000\"\n", 200);
  type(machine, "SCRATCH\n", 100);
  CHECK(answers(machine, "CAT \":D000\"\n", "PROG"));
  INFO(screen(machine));
  type(machine, "LOAD \"T:D000\"\n", 200);
  CHECK(answers(machine, "CLEAR\nRUN\n", "FROM ED"));
  INFO(screen(machine));
  check_replay(machine, 200, [](int frame) -> std::vector<std::string> {
    return frame % 40 < 6 ? std::vector<std::string>{"Key A"} : std::vector<std::string>{};
  });
}

TEST_CASE("HP-87XM: BASIC answers", "[hp85][local]") {
  TestMachine machine("hp85", "hp87xm");
  check_controls(machine);
  machine.run(kStartFrames86);
  CHECK(answers(machine, "DISP 6*7\n", " 42 "));
}

TEST_CASE("HP-85: 32K with the memory module", "[hp85][local]") {
  // LIST ends with the bytes that are free
  TestMachine small("hp85", "hp85");
  small.run(kStartFrames);
  type(small, "LIST\n", 120);
  const std::string with_16k = screen(small);
  TestMachine large("hp85", "hp85", {{"memory", std::string("32")}});
  large.run(kStartFrames);
  type(large, "LIST\n", 120);
  INFO(with_16k);
  INFO(screen(large));
  CHECK(with_16k != screen(large));
  CHECK(answers(large, "DISP 6*7\n", " 42 "));
}

TEST_CASE("HP-85: a program stored on a blank cartridge and loaded back", "[hp85][local]") {
  TestMachine machine("hp85", "hp85");
  machine.run(kStartFrames);
  machine.insert("tape", devices::HtiTape().write(), "blank.hti");
  machine.run(30);
  type(machine, "ERASETAPE\n");
  REQUIRE(tape_done(machine, 20000));
  type(machine, "10 DISP 6*7;\"FROM TAPE\"\nSTORE \"T\"\n");
  REQUIRE(tape_done(machine, 20000));

  // the cartridge now holds a directory and the program, and comes back as a file
  auto* bay = machine.session().core().service<emu::MediaBay>();
  const auto written = bay->written(machine.slot("tape"), 0);
  REQUIRE(written.has_value());
  CHECK(written->extension == "hti");
  const auto tape = devices::HtiTape::read(written->image);
  REQUIRE(tape.has_value());
  CHECK(tape->words(0) > 100);
  const auto medium = media::open_medium(written->image, "stored.hti");
  REQUIRE(medium.volumes.size() == 1);
  const auto files = medium.volumes[0].files->list();
  REQUIRE(files.size() == 1);
  CHECK(files[0].name == "T");
  CHECK(medium.volumes[0].files->read(files[0]).whole());

  type(machine, "SCRATCH\n");
  CHECK_FALSE(answers(machine, "RUN\n", " 42 FROM TAPE", 120));
  type(machine, "LOAD \"T\"\n");
  REQUIRE(tape_done(machine, 20000));
  CHECK(answers(machine, "RUN\n", " 42 FROM TAPE"));
  // the directory is in memory after the LOAD: the tape needn't move for CAT
  CHECK(answers(machine, "CAT\n", "PROG", 3000));
  INFO(screen(machine));

  // the same file in another machine
  TestMachine other("hp85", "hp85");
  other.run(kStartFrames);
  other.insert("tape", written->image, "stored.hti");
  other.run(30);
  type(other, "LOAD \"T\"\n");
  REQUIRE(tape_done(other, 20000));
  CHECK(answers(other, "RUN\n", " 42 FROM TAPE"));
}

TEST_CASE("HP-85: the Matrix ROM in the drawer", "[hp85][local]") {
  TestMachine machine("hp85", "hp85");
  machine.run(kStartFrames);
  const std::string program = "10 DIM A(2,2)\n20 MAT A=IDN\n30 DISP A(1,1);A(1,2);A(2,2)\nRUN\n";
  CHECK_FALSE(answers(machine, program, " 1  0  1", 200)); // without the ROM, MAT is no word of BASIC's
  machine.insert_file("rom1", kDrawerRoms / "rom260.bin"); // a ROM goes in with the power off
  machine.run(kStartFrames);
  CHECK(answers(machine, program, " 1  0  1", 400));
  INFO(screen(machine));
}

TEST_CASE("HP-85: PRINT goes to the paper", "[hp85][local]") {
  TestMachine machine("hp85", "hp85");
  machine.run(kStartFrames);
  const std::string paper = type(machine, "PRINT 6*7;\"ON PAPER\"\n", 120);
  INFO(paper);
  CHECK(paper.find(" 42 ON PAPER") != std::string::npos);
  auto* printer = machine.session().core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  CHECK(printer->dot_width() == 224);
}

TEST_CASE("HP-86B: BASIC on 80 columns, with 128K", "[hp85][hp86b][local]") {
  TestMachine machine("hp85", "hp86b");
  check_controls(machine);
  machine.run(kStartFrames86);
  CHECK(answers(machine, "DISP 6*7\n", " 42 "));
  // an array too big for the HP-85's memory: 5000 numbers of eight bytes
  CHECK(answers(machine, "10 DIM A(5000)\n20 A(5000)=7\n30 DISP A(5000)*6;\"BIG\"\n40 END\nRUN\n", " 42 BIG", 600));
  INFO(screen(machine));
  CHECK(machine.session().core().video().width == 640);
}

TEST_CASE("HP-86B: a disk initialised, a program stored on it and loaded back", "[hp85][hp86b][local]") {
  TestMachine machine("hp85", "hp86b");
  machine.run(kStartFrames86);
  machine.insert("disk1", std::vector<std::uint8_t>(270336, 0xFF), "blank.lif");
  machine.run(30);
  // what the screen and the cable showed, if a step doesn't come through
  const auto expect = [&](bool done, const char* step) {
    if (!done) {
      FAIL_CHECK(step << ": " << screen(machine) << "\n" << hpib_log(machine));
    }
  };
  type(machine, "INITIALIZE \"V\",\":D700\"\n");
  expect(disk_done(machine, 1500), "INITIALIZE");
  type(machine, "10 DISP 6*7;\"FROM DISK\"\nSTORE \"T:D700\"\n");
  expect(disk_done(machine, 1500), "STORE");
  auto* bay = machine.session().core().service<emu::MediaBay>();
  const auto written = bay->written(machine.slot("disk1"), 0);
  REQUIRE(written.has_value());
  CHECK(written->image.size() == 270336);
  CHECK(written->image[0] == 0x80); // a LIF volume now

  type(machine, "SCRATCH\n");
  type(machine, "LOAD \"T:D700\"\n");
  expect(disk_done(machine, 700), "LOAD");
  expect(answers(machine, "RUN\n", " 42 FROM DISK"), "RUN");
  expect(answers(machine, "CAT \":D700\"\n", "PROG", 1500), "CAT");
  CHECK(shows(machine, "[ Volume ]: V"));

  // the same disk in at power-on, in another machine
  TestMachine other("hp85", "hp86b");
  other.insert("disk1", written->image, "stored.lif");
  other.run(kStartFrames86);
  type(other, "LOAD \"T:D700\"\n");
  CHECK(disk_done(other, 700));
  CHECK(answers(other, "RUN\n", " 42 FROM DISK"));
}

TEST_CASE("HP-85: disks with the HP-IB module and the Mass Storage ROM", "[hp85][local]") {
  TestMachine machine("hp85", "hp85", {{"hpib", std::string("82937")}});
  machine.insert_file("rom1", kDrawerRoms / "rom320.bin");
  machine.insert("disk1", std::vector<std::uint8_t>(270336, 0xFF), "blank.lif");
  machine.run(kStartFrames86);
  type(machine, "INITIALIZE \"V\",\":D700\"\n");
  CHECK(disk_done(machine, 1500));
  type(machine, "10 DISP 6*7;\"DISK\"\n20 END\nSTORE \"T:D700\"\n");
  CHECK(disk_done(machine, 700));
  type(machine, "SCRATCH\n");
  type(machine, "LOAD \"T:D700\"\n");
  CHECK(disk_done(machine, 700));
  CHECK(answers(machine, "RUN\n", " 42 DISK"));
  CHECK(answers(machine, "CAT \":D700\"\n", "PROG", 1500));
  INFO(screen(machine));
  CHECK(shows(machine, "Volume:V"));
}

TEST_CASE("HP-86B: a run played twice is the same", "[hp85][hp86b][local]") {
  TestMachine machine("hp85", "hp86b");
  check_replay(machine, 500, [](int frame) -> std::vector<std::string> {
    if (frame >= 300 && frame < 306) {
      return {"Key L"};
    }
    if (frame >= 320 && frame < 326) {
      return {"Key Enter"};
    }
    return {};
  });
}

TEST_CASE("HP-85: a run played twice is the same", "[hp85][local]") {
  TestMachine machine("hp85", "hp85");
  machine.insert("tape", devices::HtiTape().write(), "blank.hti");
  check_replay(machine, 700, [](int frame) -> std::vector<std::string> {
    // CAT on a blank cartridge: the tape runs and an error comes
    constexpr std::string_view kKeys = "CAT";
    const int key = (frame - 300) / 10;
    if (frame >= 300 && key < 3 && (frame - 300) % 10 < 4) {
      return {"Key " + std::string(1, kKeys[static_cast<std::size_t>(key)])};
    }
    if (frame >= 340 && frame < 344) {
      return {"Key Enter"};
    }
    return {};
  });
}

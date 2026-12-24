// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The MULTI 8: M-BASIC starts and calculates, the controller's interrupts come back to where they broke in, tapes load
// in real time or hurried from bytes and from a recording, a program saved loads again, games start by what Vitrine
// types, the printer prints and states replay.

#include "cores/multi8/tape_line.h"
#include "cores/shared/tests/test_machine.h"
#include "host/typing/loading.h"
#include "host/typing/typist.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kSoftware = cores::testing::kLocalData / "japanz80/multi8";
constexpr int kBasicFrames = 200;
constexpr const char* kRuptus = "Ruptus (2021-06-06)(Inufuto)(JP)";

// Types a script as Vitrine's own typed loading does, and then runs on for a while.
void type(TestMachine& machine, std::string_view script, int after = 30) {
  host::Typist typist(machine.session().core(), "multi8");
  typist.type(script);
  constexpr int kMostFrames = 20000;
  int frames = 0;
  while (typist.busy() && frames < kMostFrames) {
    auto input = machine.session().make_input();
    typist.fill(input);
    machine.session().run_frame(input);
    ++frames;
  }
  REQUIRE(frames < kMostFrames);
  machine.run(after);
}

// The characters on the screen, which are in the fourth plane; in 40 columns, as it starts, every other one is unused.
std::string screen(TestMachine& machine) {
  std::string text;
  for (int at = 0; at < 0x800; ++at) { // its start moves as the text scrolls
    text += static_cast<char>(machine.peek(static_cast<std::uint16_t>(0xC000 + at), "Video RAM"));
  }
  const std::string all = text;
  for (std::size_t at = 0; at < all.size(); at += 2) {
    text += all[at];
  }
  return text;
}

bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

std::set<std::uint32_t> colours(TestMachine& machine) {
  const auto video = machine.session().core().video();
  std::set<std::uint32_t> found;
  for (int index = 0; index < video.height * video.pitch; ++index) {
    found.insert(video.pixels[index]);
  }
  return found;
}

// A file of the monitor's: some bytes for an address.
std::vector<std::uint8_t> monitor_file(std::uint16_t address, const std::vector<std::uint8_t>& contents) {
  std::vector<std::uint8_t> file;
  const auto record = [&file](const std::vector<std::uint8_t>& bytes) {
    int sum = 0;
    for (const std::uint8_t byte : bytes) {
      file.push_back(byte);
      sum += byte;
    }
    file.push_back(static_cast<std::uint8_t>(-sum));
  };
  file.push_back(0x3A);
  record({static_cast<std::uint8_t>(address >> 8), static_cast<std::uint8_t>(address & 0xFF)});
  file.push_back(0x3A);
  auto block = contents;
  block.insert(block.begin(), static_cast<std::uint8_t>(contents.size()));
  record(block);
  file.insert(file.end(), {0x3A, 0x00, 0x00});
  return file;
}

std::vector<std::uint8_t> pattern() {
  std::vector<std::uint8_t> bytes(200);
  for (std::size_t index = 0; index < bytes.size(); ++index) {
    bytes[index] = static_cast<std::uint8_t>(index * 7 + 3);
  }
  return bytes;
}

} // namespace

TEST_CASE("MULTI 8 tape line receives what it sends", "[multi8]") {
  for (const bool fast : {false, true}) {
    INFO((fast ? 1200 : 600) << " baud");
    cores::multi8::TapeLine line;
    line.set_fast(fast);
    devices::I8251 serial;
    serial.write_control(0xCE); // eight bits, two stop bits, 16 clocks to one
    serial.write_control(0x05);
    const int steps_per_clock = cores::multi8::TapeLine::kStepHz / ((fast ? 1200 : 600) * 16);
    std::int64_t clock = 0;
    const auto run = [&](int clocks) {
      for (int count = 0; count < clocks; ++count) {
        serial.run_to(++clock);
        line.clock(serial);
        for (int step = 0; step < steps_per_clock; ++step) {
          line.step(line.output());
        }
      }
    };
    run(400);
    CHECK(line.carrier());
    CHECK_FALSE(serial.receive_ready());
    for (const std::uint8_t byte : std::array<std::uint8_t, 4>{0x00, 0xFF, 0x55, 0x3A}) {
      serial.write_data(byte);
      run(500);
      REQUIRE(serial.receive_ready());
      CHECK((serial.status() & devices::I8251::kFramingError) == 0);
      CHECK(serial.read_data() == byte);
    }
    line.silence();
    CHECK_FALSE(line.carrier());
  }
}

TEST_CASE("MULTI 8 BASIC calculates (local)", "[multi8][local]") {
  TestMachine machine("multi8", "multi8");
  // 260 lines of 896 dots of 14.31818 MHz
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(61.46).epsilon(0.0002));
  machine.run(kBasicFrames);
  CHECK(shows(machine, "28370 Bytes free"));
  CHECK(machine.lit_pixels() > 1000);
  type(machine, "PRINT 6*7\n");
  CHECK(shows(machine, " 42 "));
  // small letters with a shift, and the codes of function keys
  type(machine, "{Shift+A}B{Shift+F1}");
  CHECK(shows(machine, "aBPAINT ("));
  cores::testing::check_controls(machine);
}

TEST_CASE("MULTI 8 interrupts go back where they came from (local)", "[multi8][local]") {
  // TIME$ is counted by the timer's interrupts while BASIC works: each comes as a CALL from the controller.
  TestMachine machine("multi8", "multi8");
  machine.run(kBasicFrames);
  type(machine, "10 A=0:FOR I=1 TO 2000:A=A+I:NEXT:PRINT A\nRUN\n", 900);
  CHECK(shows(machine, "2.001E+06"));
  type(machine, "PLAY \"O4L8CDEFG\":PRINT 11*11\n", 300);
  CHECK(shows(machine, " 121 "));
}

TEST_CASE("MULTI 8 draws in colour and in 40 columns (local)", "[multi8][local]") {
  TestMachine machine("multi8", "multi8");
  machine.run(kBasicFrames);
  type(machine, "LINE(0,0)-(200,100),2,BF\n", 120);
  CHECK(colours(machine).size() >= 2);
  const int narrow = machine.lit_pixels();
  type(machine, "WIDTH 40\nPRINT \"HHHHHHHHHH\"\n", 60);
  CHECK(machine.lit_pixels() != narrow);
}

TEST_CASE("MULTI 8 tapes load the same hurried (local)", "[multi8][local]") {
  const auto contents = pattern();
  std::array<int, 2> frames{};
  for (const bool hurried : {false, true}) {
    TestMachine machine("multi8", "multi8", {{"accelerate", hurried}});
    machine.insert("tape", monitor_file(0xC000, contents), "test.cmt");
    machine.run(kBasicFrames);
    type(machine, "MON\n~20R\n{Play}", 0);
    const auto loaded = [&] { return machine.memory(0xC000, contents.size()) == contents; };
    while (!loaded() && frames[hurried ? 1 : 0] < 2000) {
      machine.run(1);
      ++frames[hurried ? 1 : 0];
    }
    CHECK(loaded());
  }
  CHECK(frames[1] * 3 < frames[0]);
}

TEST_CASE("MULTI 8 saves a program to tape (local)", "[multi8][local]") {
  std::vector<std::uint8_t> image;
  {
    TestMachine machine("multi8", "multi8");
    machine.run(kBasicFrames);
    type(machine, "10 PRINT 123*3\n");
    machine.insert("tape", machine.session().core().service<emu::TapeDeckStatus>()->blank_tape()->image, "blank.csw");
    machine.press({"Record Tape"});
    type(machine, "CSAVE\"AB\"\n", 900);
    const auto written = machine.session().core().service<emu::MediaBay>()->written(machine.slot("tape"), 0);
    REQUIRE(written.has_value());
    image = written->image;
  }
  TestMachine machine("multi8", "multi8");
  machine.insert("tape", image, "saved.csw");
  type(machine, "~200CLOAD\"AB\"\n{Play}{Tape}RUN\n", 60);
  CHECK(shows(machine, " 369 "));
}

TEST_CASE("MULTI 8 games load by what is typed for them (local)", "[multi8][local]") {
  for (const std::string& name :
       {std::string(kRuptus) + ".cmt", std::string("Cross Chase (2018-10-29)(Caruso, Fabrizio).cas"),
        std::string("Cross Chase (2020-04-02)(Caruso, Fabrizio).cas")}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("multi8", "multi8");
      machine.insert_file("tape", kSoftware / name);
      const auto& factory = machine.session().factory();
      const auto script = host::loading_script(factory, emu::SettingsValues(factory.sync_schema()), name,
                                               cores::testing::read_file(kSoftware / name));
      type(machine, script);
      // Cross Chase's loader fetches the rest of the tape, and its picture rolls: it leaves the CRTC 208 lines a field
      CHECK(machine.run_until([&] { return colours(machine).size() >= 4; }, 1500));
    }
  }
}

TEST_CASE("MULTI 8 reads a recording as its bytes, and replays (local)", "[multi8][local]") {
  TestMachine machine("multi8", "multi8");
  machine.insert_file("tape", kSoftware / (std::string(kRuptus) + ".wav"));
  type(machine, "~200MON\n~20R\n{Play}{Tape}", 0);
  // The same program as bytes: 3A and the address, then blocks of 3A, a count, the bytes and their sum.
  const auto file = cores::testing::read_file(kSoftware / (std::string(kRuptus) + ".cmt"));
  REQUIRE(file.size() > 1000);
  std::vector<std::uint8_t> program;
  for (std::size_t at = 4; at + 1 < file.size() && file[at + 1] != 0; at += std::size_t{file[at + 1]} + 3) {
    const auto first = file.begin() + static_cast<std::ptrdiff_t>(at + 2);
    program.insert(program.end(), first, first + file[at + 1]);
  }
  const bool same = machine.memory(static_cast<std::uint16_t>(file[1] << 8 | file[2]), program.size()) == program;
  CHECK(same);

  type(machine, "G8000\n", 300);
  cores::testing::check_replay(machine, 600, [](int frame) -> std::vector<std::string> {
    if (frame % 40 < 4) {
      return {"Key Space"};
    }
    return frame % 80 < 50 ? std::vector<std::string>{"Key Left"} : std::vector<std::string>{};
  });
}

TEST_CASE("MULTI 8 prints (local)", "[multi8][local]") {
  TestMachine machine("multi8", "multi8");
  machine.run(kBasicFrames);
  type(machine, "LPRINT \"ABC\"");
  std::string printed;
  auto* printer = machine.session().core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  auto input = machine.session().make_input();
  input.set_pressed(*machine.session().controller().find_button("Key Return"), true);
  for (int frame = 0; frame < 60; ++frame) {
    machine.session().run_frame(frame < 4 ? input : machine.session().make_input());
    for (const std::uint8_t byte : printer->printed()) {
      printed += static_cast<char>(byte);
    }
  }
  CHECK(printed.starts_with("ABC"));
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Primo: every model boots and answers its keyboard, tapes load in real time and accelerated and read back, the
// colour adapter reads its rows, the joysticks answer the way games ask, CDOS starts from a disk and states replay.

#include "cores/primo/colour_adapter.h"
#include "cores/primo/joystick.h"
#include "devices/storage/snapshot/primo/primo_program.h"
#include "cores/primo/tape_files.h"
#include "cores/shared/tests/test_machine.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <numeric>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kSoftware = cores::testing::kLocalData / "primo/tosec";
constexpr std::array<const char*, 7> kModels = {"a-32", "a-48", "a-64", "b-32", "b-48", "b-64", "c-64"};
constexpr int kStartFrames = 150;
constexpr std::uint16_t kFree = 0x5800; // in every model's RAM, away from BASIC and the picture

// Types on the machine's keys, with the shifted characters the tests need.
void type(TestMachine& machine, std::string_view text) {
  // Frames. The C-64's ROM waits 20 ms several times over before it takes a key, and looks at SHIFT last.
  constexpr int kHold = 10;
  for (const char character : text) {
    switch (character) {
    case '\n':
      machine.press({"Key Return"}, kHold, kHold);
      break;
    case '"':
      machine.press_shifted("Key Shift", "Key 2", kHold, kHold);
      break;
    case '=':
      machine.press_shifted("Key Shift", machine.session().controller().find_button("Key +") ? "Key 0" : "Key -", kHold,
                            kHold);
      break;
    case ':':
      machine.press_shifted("Key Shift", machine.session().controller().find_button("Key +") ? "Key ." : "Key *", kHold,
                            kHold);
      break;
    case '(':
      machine.press_shifted("Key Shift", "Key 8", kHold, kHold);
      break;
    case ')':
      machine.press_shifted("Key Shift", "Key 9", kHold, kHold);
      break;
    case '$':
      machine.press_shifted("Key Shift", "Key 4", kHold, kHold);
      break;
    default:
      machine.type(std::string(1, character), kHold, kHold);
      break;
    }
  }
}

bool tape_playing(TestMachine& machine) { return machine.session().core().service<emu::TapeDeckStatus>()->playing(); }

// A machine code program of `size` bytes at kFree, as a .pri file, that doesn't start.
std::vector<std::uint8_t> test_program(std::size_t size) {
  std::vector<std::uint8_t> file = {0xD9, kFree & 0xFF, kFree >> 8, static_cast<std::uint8_t>(size & 0xFF),
                                    static_cast<std::uint8_t>(size >> 8)};
  for (std::size_t index = 0; index < size; ++index) {
    file.push_back(static_cast<std::uint8_t>(index * 37 + (index >> 5)));
  }
  file.push_back(0xC9);
  return file;
}

} // namespace

TEST_CASE("Primo tape files become the ROM's records and signal", "[primo]") {
  constexpr std::size_t kSize = 300;
  const auto files = cores::primo::read_tape_files(test_program(kSize), "TEST.pri");
  REQUIRE(files.size() == 1);
  CHECK(files[0].name == "TEST");
  // the name, 256 bytes, 44 bytes, the end
  REQUIRE(files[0].records.size() == 4);
  CHECK(files[0].records[0][0] == 0x83);
  CHECK(files[0].records[1].size() == 5 + 256 + 1);
  CHECK(files[0].records[2].size() == 5 + 44 + 1);
  CHECK(files[0].records[2][1] == 0x02);
  CHECK(files[0].records[3] == std::vector<std::uint8_t>{0xB1, 0x03, 0x03});

  // The same records as a .ptp: each with its length before it, in a file with its own.
  std::vector<std::uint8_t> body;
  for (const auto& record : files[0].records) {
    body.push_back(0x55);
    body.push_back(static_cast<std::uint8_t>(record.size() & 0xFF));
    body.push_back(static_cast<std::uint8_t>(record.size() >> 8));
    body.insert(body.end(), record.begin(), record.end());
  }
  const std::size_t total = body.size() + 3;
  std::vector<std::uint8_t> ptp = {0xFF, static_cast<std::uint8_t>(total & 0xFF),
                                   static_cast<std::uint8_t>(total >> 8)};
  ptp.insert(ptp.end(), body.begin(), body.end());
  const auto same = cores::primo::read_tape_files(ptp, "x.ptp");
  REQUIRE(same.size() == 1);
  CHECK(same[0].records == files[0].records);

  // A one takes 624 us and a zero 1876.
  const auto blocks = cores::primo::tape_blocks(files);
  REQUIRE(blocks.size() == 1);
  double seconds = 3.5;
  const auto add = [&](std::uint8_t value) {
    for (int bit = 0; bit < 8; ++bit) {
      seconds += ((value >> bit) & 1) != 0 ? 624e-6 : 1876e-6;
    }
  };
  for (int count = 0; count < 512; ++count) {
    add(0xAA);
  }
  for (const auto& record : files[0].records) {
    for (int count = 0; count < 96; ++count) {
      add(0xFF);
    }
    for (int count = 0; count < 3; ++count) {
      add(0xD3);
    }
    std::for_each(record.begin(), record.end(), add);
  }
  const auto length = std::accumulate(blocks[0].periods.begin(), blocks[0].periods.end(), std::int64_t{0});
  CHECK(static_cast<double>(length) / 3.5e6 == Catch::Approx(seconds).epsilon(0.001));

  CHECK_THROWS_AS(cores::primo::read_tape_files(std::vector<std::uint8_t>(100), "x"), devices::TapeFormatError);
  ptp.resize(ptp.size() - 2);
  CHECK_THROWS_AS(cores::primo::read_tape_files(ptp, "x"), devices::TapeFormatError);
}

TEST_CASE("Primo program files are read", "[primo]") {
  const auto program = devices::read_primo_program(std::vector<std::uint8_t>{0x00, 0x50, 0x02, 0x50, 1, 2, 3});
  CHECK(program.load == 0x5000);
  CHECK(program.start == 0x5002);
  CHECK(program.data == std::vector<std::uint8_t>{1, 2, 3});
  CHECK_FALSE(program.snapshot.has_value());
  CHECK_THROWS(devices::read_primo_program(std::vector<std::uint8_t>{0x00, 0x00, 0x00, 0x00, 1}));
  CHECK_THROWS(devices::read_primo_program(std::vector<std::uint8_t>{'P', 'S', '0', '1', 1, 2}));
}

TEST_CASE("Primo colour adapter reads its rows", "[primo]") {
  using Adapter = cores::primo::ColourAdapter;
  std::vector<std::uint8_t> bytes(Adapter::kPictureSize);
  const auto row = [&](int number) { return bytes.data() + static_cast<std::ptrdiff_t>(number) * Adapter::kRowBytes; };
  const Adapter::Picture picture(bytes.data(), Adapter::kPictureSize);
  row(0)[0] = 2; // 6x6 elements
  row(0)[1] = 0x86;
  row(0)[2] = 2;                                               // the first palette for two frames
  row(0)[4] = 1;                                               // the second for one
  std::fill_n(row(1), Adapter::kRowBytes, std::uint8_t{0xFF}); // black
  row(1)[0] = 0x1F;                                            // the margin: red
  row(1)[16 + 5] = 0xE3;                                       // green
  std::fill_n(row(2), Adapter::kRowBytes, std::uint8_t{0xFC}); // blue
  row(4)[0] = 0x05;                                            // the four dots at the left take the byte's second half
  row(40)[0] = 0x81;                                           // the picture's first row
  Adapter adapter;
  std::array<std::uint32_t, 256> dots{};

  // A new list starts behind the first palette: the third isn't in it, so the second comes first.
  adapter.next_frame(picture);
  CHECK(adapter.margin(picture) == 0xFF0000FF);
  row(0)[1] = 0x06;
  adapter.next_frame(picture);
  CHECK(adapter.margin(picture) == 0xFFFF0000);
  adapter.draw_row(picture, 40, dots.data());
  CHECK(dots[0] == 0xFF00FF00);
  CHECK(dots[1] == 0xFF000000);
  adapter.draw_row(picture, 39, dots.data());
  CHECK(dots[0] == 0xFFFF0000);
  adapter.next_frame(picture);
  CHECK(adapter.margin(picture) == 0xFFFF0000);
  adapter.next_frame(picture);
  CHECK(adapter.margin(picture) == 0xFF0000FF);
}

TEST_CASE("Primo joysticks answer a clock pulse at a time", "[primo]") {
  emu::ControllerDefinition controller("test");
  cores::primo::Joysticks sticks;
  sticks.add_buttons(controller);
  // Left, down, right, up and fire, then open contacts; the counter begins anew after a rest.
  constexpr std::array<const char*, 5> kOrder = {"P2 Left", "P2 Down", "P2 Right", "P2 Up", "P2 Fire"};
  std::int64_t now = 1'000'000;
  sticks.clock(true, now);
  for (std::size_t contact = 0; contact < kOrder.size(); ++contact) {
    INFO(kOrder[contact]);
    emu::InputFrame input(controller);
    input.set_pressed(*controller.find_button(kOrder[contact]), true);
    sticks.sample(input);
    now += 1'000'000;
    for (std::size_t pulse = 0; pulse < 8; ++pulse) {
      sticks.clock(false, now);
      sticks.clock(true, now + 200);
      now += 400;
      CHECK(sticks.line(1, now) == (pulse != contact));
      CHECK(sticks.line(0, now));
    }
  }
}

TEST_CASE("Primo models boot and calculate (local)", "[primo][local]") {
  for (const char* model : kModels) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("primo", model);
      machine.run(kStartFrames);
      CHECK(machine.lit_pixels() > 200);
      type(machine, "POKE 22528,6*7\n");
      machine.run(20);
      CHECK(machine.peek(kFree) == 42);
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("Primo keys give their characters (local)", "[primo][local]") {
  for (const char* model : {"a-64", "b-64", "c-64"}) {
    DYNAMIC_SECTION(model) {
      const bool plate_signs = model[0] != 'b'; // the C-64's ROM types the A series' signs
      TestMachine machine("primo", model);
      machine.run(kStartFrames);
      // each letter and digit, read back as BASIC sees it
      const std::string keys = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789,.-*";
      type(machine, "10 A$=INKEY$:IF A$=\"\" THEN 10\n");
      type(machine, "20 POKE 22528,ASC(A$):GOTO 10\n");
      type(machine, "RUN\n");
      machine.run(20);
      for (const char key : keys) {
        INFO("Key " << key);
        machine.press({std::string("Key ") + key}, 10, 10);
        CHECK(std::toupper(machine.peek(kFree)) == key);
      }
      machine.press_shifted("Key Shift", "Key 7", 10, 10);
      CHECK(machine.peek(kFree) == (plate_signs ? '/' : '\''));
      machine.press_shifted("Key Shift", plate_signs ? "Key +" : "Key /", 10, 10);
      CHECK(machine.peek(kFree) == '?');
    }
  }
}

TEST_CASE("Primo picture timing (local)", "[primo][local]") {
  TestMachine machine("primo", "b-64");
  // 312 lines of 64 us
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(50.0801).epsilon(0.0001));
  const auto video = machine.session().core().video();
  CHECK(video.width == 390);
  CHECK(video.height == 288);
}

TEST_CASE("Primo RAM shared with the picture slows the CPU (local)", "[primo][local]") {
  // The same loop, INC HL and JR, below and in the shared 16K, with the frame interrupt off.
  const auto count_at = [](std::uint16_t address) {
    TestMachine machine("primo", "b-64");
    machine.run(10);
    std::vector<std::uint8_t> program = {static_cast<std::uint8_t>(address & 0xFF),
                                         static_cast<std::uint8_t>(address >> 8),
                                         static_cast<std::uint8_t>(address & 0xFF),
                                         static_cast<std::uint8_t>(address >> 8),
                                         0xAF,
                                         0xD3,
                                         0x00,
                                         0x21,
                                         0x00,
                                         0x00,
                                         0x23,
                                         0x18,
                                         0xFD};
    machine.insert("program", program, "loop.pp");
    machine.run(200);
    const auto registers = [&] {
      for (const auto& value : machine.session().core().service<emu::Debuggable>()->registers()) {
        if (value.name == "HL") {
          return static_cast<int>(value.value);
        }
      }
      return 0;
    };
    const int before = registers();
    machine.run(1);
    return (registers() - before) & 0xFFFF;
  };
  const int free = count_at(0x6000);
  const int shared = count_at(0xD000);
  CHECK(free == Catch::Approx(299520 / 6 / 18).margin(2));
  CHECK(shared < free);
  CHECK(shared > free * 8 / 10);
}

TEST_CASE("Primo tapes load, accelerated or not (local)", "[primo][local]") {
  constexpr std::size_t kSize = 900;
  const auto file = test_program(kSize);
  for (const char* model : {"a-32", "b-64", "c-64"}) {
    DYNAMIC_SECTION(model) {
      std::uint64_t frames[2] = {};
      for (const bool accelerate : {false, true}) {
        INFO((accelerate ? "accelerated" : "in real time"));
        TestMachine machine("primo", model, {{"accelerate", accelerate}});
        machine.run(kStartFrames);
        machine.insert("tape", file, "T.pri");
        machine.press({"Play Tape"}, 1, 0);
        CHECK_FALSE(tape_playing(machine)); // it waits for the machine
        type(machine, "LOAD\n");
        const auto start = machine.session().core().counters().frame;
        REQUIRE(machine.run_until([&] { return tape_playing(machine); }, 50));
        REQUIRE(machine.run_until([&] { return !tape_playing(machine); }, 3000));
        frames[accelerate ? 1 : 0] = machine.session().core().counters().frame - start;
        CHECK(machine.memory(kFree, kSize) == std::vector<std::uint8_t>(file.begin() + 5, file.end() - 1));
      }
      CHECK(frames[1] * 3 < frames[0]);
    }
  }
}

TEST_CASE("Primo programs saved to tape load again (local)", "[primo][local]") {
  TestMachine machine("primo", "b-64");
  machine.run(kStartFrames);
  type(machine, "10 POKE 22528,99\n");
  machine.press({"Record Tape"}, 1, 0);
  type(machine, "SAVE\"T\"\n");
  machine.run(700);
  machine.press({"Stop Tape"}, 1, 1);
  machine.press({"Rewind Tape"}, 1, 1);
  type(machine, "NEW\n");
  machine.press({"Play Tape"}, 1, 0);
  type(machine, "LOAD\n");
  machine.run(700);
  REQUIRE(machine.peek(kFree) != 99);
  type(machine, "RUN\n");
  machine.run(30);
  CHECK(machine.peek(kFree) == 99);
}

TEST_CASE("Primo games start from tape and snapshot (local)", "[primo][local]") {
  SECTION("Centipede, on tape") {
    TestMachine machine("primo", "b-64");
    machine.run(kStartFrames);
    machine.insert_file("tape", kSoftware / "Microkey Primo - Games - [PTP] (TOSEC-v2011-09-04)" /
                                    "Centipede Primo Version (1988)(Paller Gabor)" /
                                    "Centipede Primo Version (1988)(Paller Gabor).ptp");
    machine.press({"Play Tape"}, 1, 0);
    type(machine, "LOAD\n");
    REQUIRE(machine.run_until([&] { return !tape_playing(machine); }, 3000));
    machine.run(50);
    CHECK(machine.lit_pixels() > 2000);
  }
  SECTION("Turbo Jack, a snapshot") {
    TestMachine machine("primo", "b-64");
    machine.insert_file("program", kSoftware / "Microkey Primo - Games - [PSS] (TOSEC-v2011-09-04)" /
                                       "Turbo Jack (198x)(-)(hu)[game started]" /
                                       "Turbo Jack (198x)(-)(hu)[game started].pss");
    machine.run(300);
    CHECK(machine.lit_pixels() > 2000);
  }
}

TEST_CASE("Primo CDOS starts from a disk, saves and loads (local)", "[primo][local]") {
  TestMachine machine("primo", "b-64", {{"cdos", true}});
  if (machine.session().core().service<emu::DriveActivity>() == nullptr) {
    SKIP("Local firmware is missing: the 1541's DOS");
  }
  machine.insert_file("drive8", kSoftware / "Microkey Primo - Applications - [D64] (TOSEC-v2011-09-04)" /
                                    "CDOS Bootdisk (1985)(BME-KSZK)(Primo B64)" /
                                    "CDOS Bootdisk (1985)(BME-KSZK)(Primo B64).d64");
  machine.run(kStartFrames);
  const auto address_of_commands = machine.memory(0x4152, 0x60);
  machine.press({"Key Brk", "Reset"}, 10, 0);
  machine.press({"Key Brk"}, 60, 500);
  CHECK(machine.memory(0x4152, 0x60) != address_of_commands); // BASIC's command hooks now lead into CDOS

  type(machine, "10 POKE 22528,99\n");
  type(machine, "CMD SAVE \"T\"\n");
  machine.run(400);
  type(machine, "NEW\n");
  type(machine, "CMD LOAD \"T\"\n");
  machine.run(300);
  REQUIRE(machine.peek(kFree) != 99);
  type(machine, "RUN\n");
  machine.run(30);
  CHECK(machine.peek(kFree) == 99);
  const auto written = machine.session().core().service<emu::MediaBay>()->written(machine.slot("drive8"), 0);
  REQUIRE(written.has_value());
  CHECK(written->image.size() == 174848);
}

TEST_CASE("Primo states round-trip and replay (local)", "[primo][local]") {
  for (const char* model : kModels) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("primo", model);
      cores::testing::check_replay(machine, 400, [](int frame) -> std::vector<std::string> {
        const bool down = frame > 150 && (frame / 6) % 3 == 0;
        return down ? std::vector<std::string>{(frame / 18) % 2 == 0 ? "Key D" : "Key Return"}
                    : std::vector<std::string>{};
      });
    }
  }
  SECTION("while a tape loads") {
    TestMachine machine("primo", "b-64");
    machine.run(kStartFrames);
    machine.insert("tape", test_program(2000), "T.pri");
    machine.press({"Play Tape"}, 1, 0);
    type(machine, "LOAD\n");
    cores::testing::check_replay(machine, 80, [](int) { return std::vector<std::string>{}; });
  }
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The UT-88, the Micro-80 and their descendants: the monitors answer, tapes load and are saved, programs run, the
// quasi-disk works through the stack, and states replay.

#include "cores/shared/tests/test_machine.h"
#include "cores/ut88/quasi_disk.h"
#include "cores/ut88/tape.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kMedia = cores::testing::kLocalData / "ut88";
constexpr int kStartFrames = 60;
constexpr int kKeyFrames = 6; // monitor F beeps for eight frames at each key and hears none meanwhile
constexpr int kMemoryTestFrames = 200; // the Micro-80's later monitor looks through the memory first
constexpr std::uint16_t kCharacters = 0xE800;
constexpr int kColumns = 64;

// The characters on the screen, row by row, with what isn't Latin as dots.
std::string screen(TestMachine& machine, int rows = 28) {
  std::string text;
  for (int row = 0; row < rows; ++row) {
    for (int column = 0; column < kColumns; ++column) {
      const int code = machine.peek(static_cast<std::uint16_t>(kCharacters + row * kColumns + column)) & 0x7F;
      text += code >= 0x20 && code < 0x60 ? static_cast<char>(code) : '.';
    }
    text += '\n';
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) {
  return screen(machine, 32).find(text) != std::string::npos;
}

bool tape_playing(TestMachine& machine) { return machine.session().core().service<emu::TapeDeckStatus>()->playing(); }

void type(TestMachine& machine, std::string_view text) { machine.type(text, kKeyFrames, kKeyFrames); }

// The monitor's command, and the tape started when it waits for one. The Kristall-2 gives up if it hears nothing, so
// there the tape runs first.
void load_tape(TestMachine& machine, int frames = 20000, bool tape_first = false) {
  if (tape_first) {
    machine.press({"Play Tape"}, 1, 0);
  }
  type(machine, "I\n");
  if (!tape_first) {
    machine.press({"Play Tape"}, 1, 0);
  }
  REQUIRE(machine.run_until([&] { return !tape_playing(machine); }, frames));
  constexpr int kSumFrames = 60; // the Kristall-2 adds a program's bytes up only when the tape is over
  machine.run(kSumFrames);
}

std::vector<std::uint8_t> program(std::uint16_t first, const std::vector<std::uint8_t>& bytes) {
  const auto last = static_cast<std::uint16_t>(first + bytes.size() - 1);
  std::vector<std::uint8_t> file = {static_cast<std::uint8_t>(first >> 8), static_cast<std::uint8_t>(first),
                                    static_cast<std::uint8_t>(last >> 8), static_cast<std::uint8_t>(last)};
  file.insert(file.end(), bytes.begin(), bytes.end());
  return file;
}

std::vector<std::uint8_t> pattern(std::size_t size) {
  std::vector<std::uint8_t> bytes(size);
  for (std::size_t index = 0; index < size; ++index) {
    bytes[index] = static_cast<std::uint8_t>(index * 37 + (index >> 5));
  }
  return bytes;
}

} // namespace

TEST_CASE("UT-88 tape files are checked by their addresses", "[ut88]") {
  auto file = program(0x3000, pattern(100));
  using cores::ut88::TapeKind;
  CHECK(cores::ut88::read_tape(file, "a.rku", TapeKind::Ut88).size() == 1);
  file.insert(file.begin(), 0xE6);
  CHECK(cores::ut88::read_tape(file, "a.pki", TapeKind::Ut88).size() == 1);
  file.resize(50);
  CHECK_THROWS_AS(cores::ut88::read_tape(file, "a.pki", TapeKind::Ut88), devices::TapeFormatError);
}

TEST_CASE("UT-88 tapes: a file is played with the sum and at the speed its monitor expects", "[ut88]") {
  using cores::ut88::TapeKind;
  constexpr std::uint8_t kSync = 0xE6;
  const std::vector<std::uint8_t> bare = {0x10, 0x00, 0x10, 0x03, 0xF0, 0x20, 0x30, 0x04};
  const auto data = [&](const std::vector<std::uint8_t>& file, TapeKind kind) {
    return cores::ut88::read_tape(file, "a.rku", kind)[0].data;
  };
  const auto with = [&](std::vector<std::uint8_t> more) {
    auto all = bare;
    all.insert(all.end(), more.begin(), more.end());
    return all;
  };
  CHECK(data(bare, TapeKind::Ut88) == with({0, 0, kSync, 0x01, 0x44}));
  CHECK(data(bare, TapeKind::Radio86) == with({0, 0, kSync, 0x41, 0x44}));
  // F0 + 30 carries into 20 + 04
  CHECK(data(bare, TapeKind::Kristall2) ==
        std::vector<std::uint8_t>{0x10, 0x00, 0x10, 0x03, 0x00, 0xF0, 0x20, 0x30, 0x04, 0x25, 0x20});
  const auto complete = with({0, 0, kSync, 0x12, 0x34}); // a file's own sum stays
  CHECK(data(complete, TapeKind::Ut88) == complete);
}

TEST_CASE("UT-88 quasi-disk: the port's lowest zero chooses the bank", "[ut88]") {
  constexpr std::size_t kBanks = 4;
  cores::ut88::QuasiDisk disk(kBanks);
  CHECK_FALSE(disk.selected());
  for (std::size_t bank = 0; bank < kBanks; ++bank) {
    disk.write_port(static_cast<std::uint8_t>(~(1u << bank)));
    REQUIRE(disk.selected());
    disk.write(0x1234, static_cast<std::uint8_t>(bank + 1));
  }
  disk.write_port(0xF9); // banks 1 and 2 at once: the first
  CHECK(disk.read(0x1234) == 2);
  disk.write_port(0xEF); // a fifth bank, which isn't there
  CHECK_FALSE(disk.selected());

  std::vector<std::uint8_t> image(2 * cores::ut88::QuasiDisk::kBankSize, 0x55);
  disk.add(image, "a.ramdisk");
  CHECK_FALSE(disk.written(0).has_value());
  disk.write_port(0xFE);
  CHECK(disk.read(0x1234) == 0x55);
  disk.write(0, 0xAA);
  REQUIRE(disk.written(0).has_value());
  disk.select(std::nullopt);
  CHECK(disk.written(0)->image[0] == 0xAA); // still to be saved once it is out
  CHECK_THROWS(disk.add(std::vector<std::uint8_t>(100), "b.ramdisk"));
}

TEST_CASE("UT-88 family: the monitors start and answer (local)", "[ut88][local]") {
  struct Case {
    const char* model;
    const char* monitor;
    double refresh;
  };
  for (const Case& one : {Case{"ut-88", "f", 49.6032}, Case{"micro-80", "original", 48.8281},
                          Case{"micro-80", "rk", 48.8281}, Case{"radio-99dm", "radio-99dm", 48.8281},
                          Case{"kristall-2", "kristall-2", 48.8281}}) {
    DYNAMIC_SECTION(one.model << ", monitor " << one.monitor) {
      TestMachine machine("ut88", one.model, {{"monitor", std::string(one.monitor)}});
      CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(one.refresh).epsilon(0.0001));
      machine.run(std::string_view(one.monitor) == "rk" ? kMemoryTestFrames : kStartFrames);
      INFO(screen(machine, 32));
      CHECK(machine.lit_pixels() > 100);
      type(machine, "F1000,10FF,5A\n");
      machine.run(20);
      INFO(screen(machine, 32));
      CHECK(machine.peek(0x1000) == 0x5A);
      CHECK(machine.peek(0x10FF) == 0x5A);
      CHECK(machine.peek(0x1100) == 0x00);
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("UT-88 family: tapes load, accelerated or not (local)", "[ut88][local]") {
  const auto bytes = pattern(700);
  for (const char* model : {"ut-88", "micro-80", "radio-99dm", "kristall-2"}) {
    DYNAMIC_SECTION(model) {
      std::uint64_t frames[2] = {};
      for (const bool accelerate : {false, true}) {
        INFO((accelerate ? "accelerated" : "in real time"));
        TestMachine machine("ut88", model, {{"accelerate", accelerate}});
        machine.run(kStartFrames);
        machine.insert("tape", program(0x1000, bytes), std::string(model) == "micro-80" ? "a.rk8" : "a.rku");
        const auto start = machine.session().core().counters().frame;
        load_tape(machine, 20000, std::string_view(model) == "kristall-2");
        frames[accelerate ? 1 : 0] = machine.session().core().counters().frame - start;
        INFO(screen(machine, 32));
        CHECK(machine.memory(0x1000, bytes.size()) == bytes);
      }
      CHECK(frames[1] < frames[0]);
    }
  }
}

TEST_CASE("UT-88 programs start (local)", "[ut88][local]") {
  struct Case {
    const char* file;
    const char* command;
  };
  for (const Case& one : {Case{"tetris.rku", "G3000\n"}, Case{"2048.rku", "G0\n"}, Case{"klad.rku", "G0\n"},
                          Case{"lrunner.rku", "G0\n"}, Case{"basic80.rku", "G0\n"}}) {
    DYNAMIC_SECTION(one.file) {
      TestMachine machine("ut88", "ut-88");
      machine.run(kStartFrames);
      machine.insert_file("tape", kMedia / "tapes" / one.file);
      load_tape(machine);
      const auto before = screen(machine);
      type(machine, one.command);
      machine.run(200);
      INFO(before << "\n" << screen(machine));
      CHECK(screen(machine) != before);
      CHECK(machine.lit_pixels() > 200);
    }
  }
}

TEST_CASE("UT-88 CP/M runs from the quasi-disk (local)", "[ut88][local]") {
  TestMachine machine("ut88", "ut-88");
  machine.run(kStartFrames);
  machine.insert_file("quasidisk", kMedia / "quasidisk/QuasiDisk.bin");
  for (const char* part : {"cpm64_ccp.rku", "cpm64_bdos.rku", "cpm64_bios.rku", "cpm64_monitorf_addon.rku"}) {
    machine.insert_file("tape", kMedia / "tapes" / part);
    load_tape(machine);
  }
  type(machine, "GDA00\n");
  machine.run(300);
  type(machine, "DIR\n");
  machine.run(300);
  INFO(screen(machine));
  CHECK(shows(machine, "PIP"));
}

TEST_CASE("Micro-80 programs start (local)", "[ut88][local]") {
  struct Case {
    const char* model;
    const char* monitor;
    const char* file;
    const char* shown;
  };
  constexpr const char* kBasic = "Mikro-80 BASIC (1984)(-).rk8";
  constexpr const char* kCrossChase = "Cross Chase (2021-05-13)(Caruso, Fabrizio).rk8";
  for (const Case& one : {Case{"micro-80", "original", kBasic, "BASIC"},
                          Case{"micro-80", "original", kCrossChase, "C R O S S"},
                          Case{"micro-80", "rk", kBasic, "BASIC"},
                          Case{"radio-99dm", "radio-99dm", kBasic, "BASIC"},
                          Case{"kristall-2", "kristall-2", kBasic, "BASIC"},
                          Case{"kristall-2", "kristall-2", kCrossChase, "C R O S S"}}) {
    DYNAMIC_SECTION(one.model << ", monitor " << one.monitor << ", " << one.file) {
      const bool kristall = std::string_view(one.model) == "kristall-2";
      TestMachine machine("ut88", one.model, {{"monitor", std::string(one.monitor)}});
      machine.run(std::string_view(one.monitor) == "rk" ? kMemoryTestFrames : kStartFrames);
      machine.insert_file("tape", kMedia / "micro80" / one.file);
      load_tape(machine, 60000, kristall);
      type(machine, kristall ? "J0\n" : "G0\n");
      machine.run(300);
      INFO(screen(machine, 32));
      CHECK(shows(machine, one.shown));
    }
  }
}

TEST_CASE("Micro-80 ROM disk: the monitor reads its menu (local)", "[ut88][local]") {
  TestMachine machine("ut88", "micro-80", {{"monitor", std::string("rk")}});
  machine.insert_file("romdisk", kMedia / "romdisk/romdisk.bin");
  machine.run(kMemoryTestFrames);
  type(machine, "R7E00,7FFF\nG0\n");
  machine.run(150);
  INFO(screen(machine, 32));
  CHECK(shows(machine, "ROM-DISK"));
  CHECK(shows(machine, "TETRIS"));
}

TEST_CASE("UT-88 first module: the keypad, the digits and a tape (local)", "[ut88][local]") {
  TestMachine machine("ut88", "ut-88-board");
  machine.run(kStartFrames);
  CHECK(machine.peek(0, "Digits") == 0x11); // ready: the digits at the right
  cores::testing::check_controls(machine);
  machine.insert_file("tape", kMedia / "tapes/labyrinth.pki");
  machine.type("A0000", 10, 10); // it looks at a key a third of a second after the one before
  machine.press({"Play Tape"}, 1, 0);
  REQUIRE(machine.run_until([&] { return !tape_playing(machine); }, 20000));
  machine.run(60);
  const auto file = cores::testing::read_file(kMedia / "tapes/labyrinth.pki");
  const std::vector<std::uint8_t> bytes(file.begin() + 5, file.begin() + 5 + 0x300);
  CHECK(machine.memory(0xC000, bytes.size()) == bytes);
}

TEST_CASE("UT-88 family: states replay (local)", "[ut88][local]") {
  for (const char* model : {"ut-88", "ut-88-board", "micro-80", "radio-99dm", "kristall-2"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("ut88", model);
      const std::string keys = "F0123";
      cores::testing::check_replay(machine, 200, [&](int frame) -> std::vector<std::string> {
        const auto at = static_cast<std::size_t>(frame / 10);
        if (frame < kStartFrames || frame % 10 >= 5) {
          return {};
        }
        return {"Key " + std::string(1, keys[at % keys.size()])};
      });
    }
  }
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The IQ 151: its languages boot and calculate, texts load from tape in real time and accelerated and are written
// back, CP/M starts from a disk, and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kData = cores::testing::kLocalData / "iq151";
constexpr int kStartFrames = 150;
constexpr std::uint16_t kScreen32 = 0xEC00;
constexpr std::uint16_t kScreen64 = 0xE800;

std::string screen(TestMachine& machine, std::uint16_t start) {
  std::string text;
  for (const std::uint8_t byte : machine.memory(start, static_cast<std::size_t>(0xF000 - start))) {
    text.push_back(static_cast<char>(byte & 0x7F));
  }
  return text;
}
bool shows(TestMachine& machine, std::uint16_t start, std::string_view text) {
  return screen(machine, start).find(text) != std::string::npos;
}

std::vector<std::uint8_t> bytes_of(std::string_view text) { return {text.begin(), text.end()}; }

// A record of Intel hex.
std::string hex_record(std::uint16_t address, const std::vector<std::uint8_t>& data) {
  std::vector<std::uint8_t> bytes = {static_cast<std::uint8_t>(data.size()), static_cast<std::uint8_t>(address >> 8),
                                     static_cast<std::uint8_t>(address), 0};
  bytes.insert(bytes.end(), data.begin(), data.end());
  int sum = 0;
  for (const std::uint8_t byte : bytes) {
    sum += byte;
  }
  bytes.push_back(static_cast<std::uint8_t>(-sum));
  std::string out = ":";
  for (const std::uint8_t byte : bytes) {
    char digits[3];
    std::snprintf(digits, sizeof digits, "%02X", static_cast<unsigned>(byte));
    out += digits;
  }
  return out + "\r\n";
}

bool tape_playing(TestMachine& machine) { return machine.session().core().service<emu::TapeDeckStatus>()->playing(); }

} // namespace

TEST_CASE("IQ 151 BASIC boots and calculates (local)", "[iq151][local]") {
  for (const char* module : {"basic6", "basicg"}) {
    DYNAMIC_SECTION(module) {
      TestMachine machine("iq151", "iq151", {{"module", std::string(module)}});
      machine.run(kStartFrames);
      CHECK(machine.lit_pixels() > 200);
      machine.type("POKE 20000,42\n");
      machine.run(20);
      CHECK(machine.peek(20000) == 42);
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("IQ 151 picture timing (local)", "[iq151][local]") {
  TestMachine machine("iq151", "iq151");
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(50.0).epsilon(0.02));
}

TEST_CASE("IQ 151 machine code loads from tape, accelerated or not (local)", "[iq151][local]") {
  constexpr std::uint16_t kLoad = 0x5000;
  // LXI H,5100; MVI M,77; JMP $ and 60 bytes of data
  std::vector<std::uint8_t> code = {0x21, 0x00, 0x51, 0x36, 0x77, 0xC3, 0x05, 0x50};
  std::string text = hex_record(kLoad, code);
  std::vector<std::uint8_t> data;
  for (int index = 0; index < 60; ++index) {
    data.push_back(static_cast<std::uint8_t>(index * 37 + 5));
  }
  text += hex_record(0x5080, data) + ":00500000B0\r\n";
  std::uint64_t frames[2] = {};
  for (const bool accelerate : {false, true}) {
    INFO((accelerate ? "accelerated" : "in real time"));
    TestMachine machine("iq151", "iq151", {{"accelerate", accelerate}, {"module", std::string("none")}});
    machine.run(kStartFrames);
    machine.insert("tape", bytes_of(text), "t.hex");
    machine.type("L\n");
    machine.press({"Play Tape"}, 1, 0);
    const auto start = machine.session().core().counters().frame;
    CHECK(machine.run_until([&] { return machine.peek(0x5100) == 0x77; }, 3000));
    frames[accelerate ? 1 : 0] = machine.session().core().counters().frame - start;
    CHECK(machine.memory(kLoad, code.size()) == code);
    CHECK(machine.memory(0x5080, data.size()) == data);
  }
  CHECK(frames[1] < frames[0]);
}

TEST_CASE("IQ 151 BASIC programs load from tape and are saved (local)", "[iq151][local]") {
  TestMachine machine("iq151", "iq151");
  machine.run(kStartFrames);
  machine.insert("tape", bytes_of("10 POKE 20000,99\r\n20 END\r\n"), "t.bas");
  machine.type("MLOAD\n");
  machine.press({"Play Tape"}, 1, 0);
  machine.run_until([&] { return !tape_playing(machine); }, 3000);
  machine.run(50);
  machine.type("RUN\n");
  machine.run(30);
  CHECK(machine.peek(20000) == 99);

  machine.press({"Record Tape"}, 1, 0);
  machine.type("MSAVE\n");
  machine.run(1000);
  machine.press({"Stop Tape"}, 1, 1);
  machine.press({"Rewind Tape"}, 1, 1);
  machine.type("NEW\nPOKE 20000,1\nMLOAD\n");
  machine.press({"Play Tape"}, 1, 0);
  machine.run(1000);
  machine.type("RUN\n");
  machine.run(30);
  CHECK(machine.peek(20000) == 99);
}

TEST_CASE("IQ 151 games start from tape (local)", "[iq151][local]") {
  TestMachine machine("iq151", "iq151", {{"module", std::string("none")}});
  machine.run(kStartFrames);
  machine.insert_file("tape", kData / "text/invaders.hex");
  machine.type("L\n");
  machine.press({"Play Tape"}, 1, 0);
  CHECK(machine.run_until([&] { return !tape_playing(machine); }, 6000));
  machine.run(200);
  CHECK_FALSE(shows(machine, kScreen32, ">L"));
  CHECK(machine.lit_pixels() > 1000);
}

TEST_CASE("IQ 151 AMOS starts (local)", "[iq151][local]") {
  TestMachine machine("iq151", "iq151", {{"module", std::string("amos")}});
  machine.run(kStartFrames);
  machine.type("C8000\n");
  machine.run(100);
  CHECK(shows(machine, kScreen32, "AMOS"));
}

TEST_CASE("IQ 151 CP/M starts from a disk (local)", "[iq151][local]") {
  struct Disk {
    const char* file;
    const char* ram; // each disk's system is made for one size: with another the ROM offers to write it anew
  };
  const auto disk = GENERATE(Disk{"disk/System-CPM.IQD", "32"}, Disk{"disk/felnet_pascal.IQD", "64"});
  TestMachine machine("iq151", "iq151-disk", {{"ram", std::string(disk.ram)}});
  machine.insert_file("disk1", kData / disk.file);
  machine.run(kStartFrames);
  machine.type("GFFF8\n");
  machine.run(50);
  machine.type("0");
  machine.run(1500);
  INFO(screen(machine, kScreen64));
  CHECK(shows(machine, kScreen64, "A>"));
}

TEST_CASE("IQ 151 states round-trip and replay (local)", "[iq151][local]") {
  for (const char* model : {"iq151", "iq151-disk"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("iq151", model);
      cores::testing::check_replay(machine, 500, [](int frame) -> std::vector<std::string> {
        const bool down = frame > 150 && (frame / 6) % 3 == 0;
        return down ? std::vector<std::string>{(frame / 18) % 2 == 0 ? "Key D" : "Key Enter"}
                    : std::vector<std::string>{};
      });
    }
  }
}

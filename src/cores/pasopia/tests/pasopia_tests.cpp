// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Pasopias: BASIC answers the keyboard, tapes load, PACs keep what is written, and states replay.

#include "cores/pasopia/pac.h"
#include "cores/pasopia/video7.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

constexpr const char* kModels[] = {"pasopia7", "pasopia"};
constexpr int kBootFrames = 300;

// To BASIC's prompt, past its questions: how many files, and on the Pasopia 7 how many disk drives before that.
void start_basic(TestMachine& machine) {
  machine.run(kBootFrames);
  machine.type("\n");
  machine.run(100);
  machine.type("\n");
  machine.run(100);
}

TEST_CASE("Pasopia BASIC answers the keyboard (local)", "[pasopia][local]") {
  for (const char* model : kModels) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("pasopia", model);
      start_basic(machine);
      CHECK(machine.lit_pixels() > 500);
      machine.type("POKE 45000,42\n");
      machine.run(20);
      CHECK(machine.peek(45000, "RAM") == 42);
    }
  }
}

TEST_CASE("Pasopia frames last as long as their sound (local)", "[pasopia][local]") {
  for (const char* model : kModels) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("pasopia", model);
      CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(59.92).margin(0.01));
      std::size_t samples = 0;
      for (int frame = 0; frame < 600; ++frame) {
        machine.run(1);
        samples += machine.session().core().audio().samples.size() / 2;
      }
      CHECK(static_cast<double>(samples) / 48000.0 == Catch::Approx(600 / 59.92).margin(0.01));
    }
  }
}

TEST_CASE("Pasopia states round-trip and replay (local)", "[pasopia][local]") {
  for (const char* model : kModels) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("pasopia", model, {{"pac1", std::string("ram32")}, {"disk_unit", true}});
      start_basic(machine);
      cores::testing::check_replay(machine, 200, [](int frame) -> std::vector<std::string> {
        const bool down = (frame / 6) % 3 == 0;
        return down ? std::vector<std::string>{(frame / 18) % 2 == 0 ? "Key D" : "Key Enter"}
                    : std::vector<std::string>{};
      });
    }
  }
}

// The files as they were found: TOSEC's names.
const std::filesystem::path kLocal = cores::testing::kLocalData / "pasopia";
const std::string kTape = "Ruptus (2021-01-02)(Inufuto)(JP)(Tape 1 of 2)";
const std::string kPac = "Sample Program (198x)(Toshiba)(JP)[PZA-383]";
const std::string kDisk = "Cross Chase (2021-05-13)(Caruso, Fabrizio)";

TEST_CASE("Pasopia tapes load, accelerated or not (local)", "[pasopia][local]") {
  const auto path = kLocal / "tosec" / "Toshiba Pasopia - Games - [WAV] (TOSEC-v2022-06-08)" / kTape / (kTape + ".wav");
  for (const char* model : kModels) {
    DYNAMIC_SECTION(model) {
      std::vector<int> frames;
      for (const bool accelerate : {true, false}) {
        TestMachine machine("pasopia", model, {{"accelerate", accelerate}});
        machine.insert_file("tape", path);
        start_basic(machine);
        machine.type("CLOAD\n");
        machine.press({"Play Tape"}, 4, 0);
        // the program is three lines, the second of which names the next file on the tape
        const std::string name = "RUPTUS";
        int frame = 0;
        const auto found = [&] {
          const auto memory = machine.memory(0x8000, 0x4000);
          return std::ranges::search(memory, name).begin() != memory.end();
        };
        while (!found() && frame < 600) {
          machine.run(1);
          ++frame;
        }
        CHECK(found());
        frames.push_back(frame);
      }
      CHECK(frames[0] < frames[1]);
    }
  }
}

TEST_CASE("Pasopia 7 runs a program from a PAC (local)", "[pasopia][local]") {
  TestMachine machine("pasopia", "pasopia7");
  machine.insert_file("pac1", kLocal / "tosec" / "Toshiba Pasopia - Demos - [BIN] (TOSEC-v2019-12-18)" / kPac /
                                  (kPac + ".bin"));
  start_basic(machine);
  machine.press({"Key Caps"});
  machine.type("RUN ");
  machine.press_shifted("Key Shift", "Key 2");
  machine.type("NEON");
  machine.press_shifted("Key Shift", "Key 2");
  machine.type("\n");
  machine.run(900);
  CHECK(machine.lit_pixels() > 100000); // a magenta word on white
}

TEST_CASE("Pasopia 7 starts a disk (local)", "[pasopia][local]") {
  TestMachine machine("pasopia", "pasopia7", {{"disk_unit", true}});
  machine.insert_file("disk1", kLocal / "tosec7" / "Toshiba Pasopia 7 - Games (TOSEC-v2021-07-25)" / kDisk /
                                   (kDisk + ".dsk"));
  machine.run(900);
  // the title is red, which BASIC's questions are not
  const auto video = machine.session().core().video();
  const std::span pixels(video.pixels, static_cast<std::size_t>(video.pitch) * static_cast<std::size_t>(video.height));
  CHECK(std::ranges::count(pixels, 0xFFFF0000u) > 200);
}

TEST_CASE("Pasopia PACs hold an address and give its byte", "[pasopia]") {
  cores::pasopia::PacSlot slot({"pac1", "PAC", {"bin"}, true});
  CHECK(slot.read() == 0xFF);
  slot.fit_ram(0x8000);
  slot.write(0, 0x34);
  slot.write(1, 0x12);
  slot.write(2, 0x56);
  slot.write(0, 0x35);
  CHECK(slot.read() == 0x00);
  slot.write(0, 0x34);
  CHECK(slot.read() == 0x56);
  CHECK_THROWS(slot.add(std::vector<std::uint8_t>(0x5000), "odd.bin"));
  slot.add(std::vector<std::uint8_t>(0x4000, 0x77), "pac.bin");
  CHECK(slot.read() == 0x77);
  CHECK_FALSE(slot.written(0).has_value());
  slot.write(2, 0x78);
  REQUIRE(slot.written(0).has_value());
}

TEST_CASE("Pasopia 7 cells take their green dots from the plane or from their colour", "[pasopia]") {
  // one cell of the graphics mode, all of whose dots are set in the green plane alone
  for (const auto& [attribute, colour] : {std::pair{0x08, 0xFF00FF00u}, std::pair{0x0A, 0xFFFF0000u}}) {
    cores::pasopia::Display display;
    cores::pasopia::Video7 video(display);
    video.power_on();
    display.power_on();
    constexpr std::array<std::uint8_t, 12> kRegisters = {113, 80, 90, 0x3A, 31, 6, 25, 28, 0, 7, 0x20, 0};
    for (std::size_t index = 0; index < kRegisters.size(); ++index) {
      display.write_index(static_cast<std::uint8_t>(index));
      display.write_data(kRegisters[index]);
    }
    video.write_mode(0xA0); // graphics, 80 columns
    video.write_control(0x04);
    video.write_planes(0);
    for (int entry = 0; entry < 16; ++entry) {
      video.write(entry, static_cast<std::uint8_t>(entry & 7));
    }
    video.write_control(0);
    video.write_attribute(static_cast<std::uint8_t>(attribute));
    video.write_planes(0x44);
    for (int address = 0; address < 0x4000; ++address) {
      video.write(address, 0xFF);
    }
    for (int frame = 0; frame < 20; ++frame) {
      video.run_until(cores::pasopia::Display::kFrameTicks, true);
      display.end_frame();
    }
    const auto view = display.view();
    const std::ptrdiff_t middle = static_cast<std::ptrdiff_t>(view.height / 2) * view.pitch + view.width / 2;
    CHECK(view.pixels[middle] == colour);
  }
}

TEST_CASE("Pasopia 7 planes take the CPU's data together", "[pasopia]") {
  cores::pasopia::Display display;
  cores::pasopia::Video7 video(display);
  video.power_on();
  video.write_control(0);
  video.write_planes(0x73); // all three selected, data to blue and red only
  video.write(5, 0x5A);
  CHECK(video.planes()[5] == 0x5A);
  CHECK(video.planes()[0x4005] == 0x5A);
  CHECK(video.planes()[0x8005] == 0xFF);
  video.write_planes(0x11);
  CHECK(video.read(5) == 0x5A);
}

} // namespace

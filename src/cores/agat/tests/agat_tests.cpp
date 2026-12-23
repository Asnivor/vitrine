// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Agat: both models boot to their monitors, their keyboards type, disks of both sizes start, a tape saved loads
// back in real time and accelerated, and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kSoftware = cores::testing::kLocalData / "agat";

// In the monitor, with nothing for the disk drives to do.
void to_monitor(TestMachine& machine) {
  machine.run(60);
  machine.press({"Reset"}, 4, 60);
}

void run_code(TestMachine& machine, const std::vector<std::uint8_t>& code) {
  auto* bus = machine.session().core().service<emu::MemoryDomains>()->find("System Bus");
  REQUIRE(bus != nullptr);
  constexpr std::uint16_t kStart = 0x6000;
  for (std::size_t index = 0; index < code.size(); ++index) {
    bus->poke(kStart + index, code[index]);
  }
  REQUIRE(machine.session().core().service<emu::Debuggable>()->set_register("PC", kStart));
  machine.run(2);
}

std::set<std::uint32_t> colours_of(TestMachine& machine) {
  const auto video = machine.session().core().video();
  const std::size_t count = static_cast<std::size_t>(video.pitch) * static_cast<std::size_t>(video.height);
  return {video.pixels, video.pixels + count};
}

} // namespace

TEST_CASE("Agat monitors answer their keyboards (local)", "[agat][local]") {
  for (const auto& [model, monitor] : {std::pair{"agat7", "9"}, std::pair{"agat9", "9"}, std::pair{"agat9", "91"}}) {
    DYNAMIC_SECTION(model << " " << monitor) {
      TestMachine machine("agat", model, {{"monitor", std::string(monitor)}});
      cores::testing::check_controls(machine);
      to_monitor(machine);
      CHECK(machine.lit_pixels() > 20);
      machine.press({"Key 3"});
      machine.press({"Key 0"});
      machine.press({"Key 0"});
      machine.press_shifted("Key Left Shift", "Key ;", 4, 4);
      machine.press({"Key Left"});
      machine.press({"Key :"});
      machine.press({"Key 5"});
      machine.press({"Key A"});
      machine.press({"Key Enter"});
      CHECK(machine.peek(0x0300) == 0x5A); // "300:5A" stores a byte
    }
  }
}

TEST_CASE("Agat picture timing (local)", "[agat][local]") {
  TestMachine machine("agat", "agat7");
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(10.5e6 / (312 * 672)));
  const auto video = machine.session().core().video();
  CHECK(video.width == 592);
  CHECK(video.height == 288);
}

TEST_CASE("The Agat-9 maps its memory in eight windows (local)", "[agat][local]") {
  TestMachine machine("agat", "agat9", {{"memory", std::string("256")}});
  to_monitor(machine);
  run_code(machine,
           {
               0x78,                                           // SEI
               0xA9, 0x11, 0x8D, 0x19, 0xC1, 0x8D, 0x00, 0x20, // window 1 to bank 9; &11 there
               0xA9, 0x22, 0x8D, 0x99, 0xC2, 0x8D, 0x00, 0x20, // and to the card's bank 9; &22 there
               0x8D, 0x19, 0xC2,                               // the card lets go
               0xAD, 0x00, 0x20, 0x8D, 0x00, 0x03, 0xAD, 0x10, 0xC1, 0x8D, 0x01, 0x03, // the window says its bank
               0x8D, 0x83, 0xC0, // upper memory for reading and writing
               0xA9, 0x33, 0x8D, 0x00, 0xE0, 0xAD, 0x00, 0xE0, 0x8D, 0x02, 0x03, 0xAD,
               0x80, 0xC0, 0x8D, 0x03, 0x03, 0x4C, 0x34, 0x60, // stay here
           });
  CHECK(machine.peek(0x0300) == 0x11);
  CHECK(machine.peek(0x0301) == 0x19);
  CHECK(machine.peek(0x0302) == 0x33);
  CHECK(machine.peek(0x0303) == 0x83);
}

TEST_CASE("The Agats' cards bank the rest of an Agat-7's memory (local)", "[agat][local]") {
  for (const int slot : {4, 6}) {
    DYNAMIC_SECTION("slot " << slot) {
      TestMachine machine("agat", "agat7", {{"card", std::to_string(slot)}});
      to_monitor(machine);
      const auto port = static_cast<std::uint8_t>(0xC0 + slot);
      run_code(machine, {
                            0x78, 0xA9, 0x44, 0x8D, 0x08, port, 0x8D, 0x00, 0x80, // its first bank
                            0xA9, 0x55, 0x8D, 0x09, port, 0x8D, 0x00, 0x80,       // its second
                            0x8D, 0x18, port, 0xA9, 0x66, 0x8D, 0x00, 0x80,       // the first again, protected
                            0xAD, 0x00, 0x80, 0x8D, 0x00, 0x03, 0xAD, 0x00, port, 0x8D, 0x01, 0x03, 0x4C, 0x25, 0x60,
                        });
      CHECK(machine.peek(0x0300) == 0x44);
      CHECK(machine.peek(0x0301) == 0x18);
    }
  }
}

TEST_CASE("Agat pictures have their colours (local)", "[agat][local]") {
  TestMachine machine("agat", "agat9");
  to_monitor(machine);
  // 128x128 in sixteen colours from &2000: every byte pairs two of them. The waiting monitor has its screen in
  // window 1.
  run_code(machine, {0x78, 0x8D, 0x11, 0xC1, 0xA2, 0x00, 0x8A, 0x9D, 0x00, 0x20, 0xE8, 0xD0, 0xF9, 0x8D, 0x11, 0xC7,
                     0x4C, 0x10, 0x60});
  CHECK(colours_of(machine).size() == 15); // black at half brightness is black
}

TEST_CASE("Agat disks start (local)", "[agat][local]") {
  struct Disk {
    const char* model;
    const char* drives;
    const char* file;
  };
  for (const Disk& disk : {Disk{"agat7", "both", "arc/x_systems/IKP/7/800/IKP_7A.DSK"},
                           Disk{"agat7", "small", "arc/x_systems/SHKOLNIC.7/08_03_88.DSK"},
                           Disk{"agat9", "both", "arc/x_systems/IKP/9/800_88a/IKP_9.DSK"},
                           Disk{"agat9", "small", "arc/x_systems/DOSS/9/SYS9_140.DS1"}}) {
    DYNAMIC_SECTION(disk.model << " " << disk.file) {
      TestMachine machine("agat", disk.model, {{"drives", std::string(disk.drives)}});
      machine.run(100);
      const int before = machine.lit_pixels();
      const std::filesystem::path path = kSoftware / disk.file;
      if (!std::filesystem::exists(path)) {
        SKIP("Local disk is missing: " << disk.file);
      }
      machine.insert("disk1", cores::testing::read_file(path), "disk.dsk"); // one's name ends in its number
      machine.run(900);
      CHECK(machine.lit_pixels() != before);
      if (std::string_view(disk.file).ends_with("SYS9_140.DS1")) { // to a prompt, which waits for a command
        machine.type("CATALOG\n");
        machine.run(200);
      }
      CHECK(machine.lit_pixels() > 200);
    }
  }
}

TEST_CASE("Agat tapes load back what was saved (local)", "[agat][local]") {
  TestMachine recorder("agat", "agat7");
  to_monitor(recorder);
  const auto saved = recorder.memory(0xF800, 0x100);
  recorder.insert("tape",
                  std::vector<std::uint8_t>{'R', 'I', 'F',  'F',  0x2C, 0,   0,   0,   'W', 'A', 'V', 'E',  'f',
                                            'm', 't', ' ',  16,   0,    0,   0,   1,   0,   1,   0,   0x44, 0xAC,
                                            0,   0,   0x44, 0xAC, 0,    0,   1,   0,   8,   0,   'd', 'a',  't',
                                            'a', 8,   0,    0,    0,    128, 128, 128, 128, 128, 128, 128,  128},
                  "blank.wav");
  recorder.press({"Record Tape"});
  recorder.type("F800.F8FFW\n");
  recorder.run(800);
  recorder.press({"Stop Tape"});
  const auto tape = recorder.session().core().service<emu::MediaBay>()->written(recorder.slot("tape"), 0);
  REQUIRE(tape.has_value());

  for (const char* model : {"agat7", "agat9"}) {
    DYNAMIC_SECTION(model) {
      const bool is_9 = std::string_view(model) == "agat9";
      std::vector<int> frames;
      for (const bool accelerate : {false, true}) {
        TestMachine player("agat", model, {{"accelerate", accelerate}});
        to_monitor(player);
        player.insert("tape", tape->image, "saved.csw");
        if (is_9) {
          // Its monitor has the routine, at &FF07, but no command that reaches it.
          run_code(player, {0x78, 0xA2, 0x00, 0x86, 0x3C, 0x86, 0x31, 0xA9, 0x70, 0x85, 0x3D, 0x85, 0x3F, 0xA9, 0xFF,
                            0x85, 0x3E, 0xA0, 0x00, 0x20, 0x07, 0xFF, 0xA9, 0x5A, 0x8D, 0x00, 0x03, 0x4C, 0x1B, 0x60});
        } else {
          player.type("7000.70FFR\n");
        }
        player.press({"Play Tape"});
        int count = 0;
        while (count < 1500 && player.memory(0x7000, 0x100) != saved) {
          player.run(1);
          ++count;
        }
        CHECK(player.memory(0x7000, 0x100) == saved);
        frames.push_back(count);
        player.run(100);
        if (is_9) {
          CHECK(player.peek(0x0300) == 0x5A); // the tape's sum was read too
        }
      }
      CHECK(frames[1] < frames[0] / 2);
    }
  }
}

TEST_CASE("Agat paddles count down (local)", "[agat][local]") {
  TestMachine machine("agat", "agat9");
  to_monitor(machine);
  // PTRIG; count in X while paddle 0's bit is high; then again
  run_code(machine, {0x78, 0xAD, 0x70, 0xC0, 0xA2, 0x00, 0xEA, 0xAD, 0x64, 0xC0, 0x10,
                     0x04, 0xE8, 0x4C, 0x06, 0x60, 0x8E, 0x00, 0x03, 0x4C, 0x01, 0x60});
  machine.press({"P1 Left"}, 4, 0);
  CHECK(machine.peek(0x0300) <= 1);
  machine.press({"P1 Right"}, 4, 0);
  CHECK(machine.peek(0x0300) > 150);
}

TEST_CASE("Agat states replay the same (local)", "[agat][local]") {
  for (const char* model : {"agat7", "agat9"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("agat", model);
      machine.insert_file("disk1",
                          kSoftware / (std::string(model) == "agat7" ? "arc/x_systems/IKP/7/800/IKP_7A.DSK"
                                                                     : "arc/x_systems/IKP/9/800_88a/IKP_9.DSK"));
      cores::testing::check_replay(machine, 700, [](int frame) -> std::vector<std::string> {
        return frame % 20 < 5 ? std::vector<std::string>{"Key A"} : std::vector<std::string>{};
      });
    }
  }
}

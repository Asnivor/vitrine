// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Orion-128: every ROM boots and answers its keyboard, tapes load through CH4 in real time and accelerated,
// recordings read back, programs and disks run, the AY's own test finds it, and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <set>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kSoftware = cores::testing::kLocalData / "orion128";
const std::filesystem::path kRomDisk = kSoftware / "cart/romdisk.bin"; // ORDOS with its shell, VC
const std::filesystem::path kOrdos = kSoftware / "cart/ordos403.bin";  // ORDOS with its prompt

constexpr std::uint16_t kPicture = 0xC000;
constexpr std::uint16_t kRamDisk = 0x0000; // where ORDOS keeps drive B's first file, in RAM page 1

bool tape_playing(TestMachine& machine) { return machine.session().core().service<emu::TapeDeckStatus>()->playing(); }

std::vector<std::uint8_t> ram(TestMachine& machine, std::uint32_t address, std::size_t size) {
  auto* domain = machine.session().core().service<emu::MemoryDomains>()->find("RAM");
  REQUIRE(domain != nullptr);
  std::vector<std::uint8_t> out(size);
  for (std::size_t index = 0; index < size; ++index) {
    out[index] = domain->peek(address + index);
  }
  return out;
}

std::set<std::uint32_t> colours_of(TestMachine& machine) {
  const auto video = machine.session().core().video();
  const std::size_t count = static_cast<std::size_t>(video.pitch) * static_cast<std::size_t>(video.height);
  return {video.pixels, video.pixels + count};
}

// Moves the shell's cursor down to an entry and starts it.
void start_entry(TestMachine& machine, int entry) {
  for (int step = 0; step < entry; ++step) {
    machine.press({"Key Down"}, 3, 8);
  }
  machine.press({"Key Enter"}, 3, 5);
}
constexpr int kAlt33 = 2;
constexpr int kCh4 = 3;
constexpr int kDos = 4;

std::vector<std::uint8_t> ordos_file(std::uint16_t load, const std::vector<std::uint8_t>& bytes) {
  std::vector<std::uint8_t> file = {'T', 'E', 'S', 'T', '$', ' ', ' ', ' '};
  for (const std::size_t word : {static_cast<std::size_t>(load), bytes.size(), std::size_t{0}, std::size_t{0}}) {
    file.push_back(static_cast<std::uint8_t>(word & 0xFF));
    file.push_back(static_cast<std::uint8_t>(word >> 8));
  }
  file.insert(file.end(), bytes.begin(), bytes.end());
  return file;
}

struct Boot {
  const char* model;
  const char* monitor;
};
constexpr Boot kBoots[] = {{"orion-128", "2"},
                           {"orion-128", "2.2"},
                           {"orion-128", "2-ms7007"},
                           {"z80-card-2", "z3.1"},
                           {"z80-card-2", "z3.2"},
                           {"z80-card-2", "z3.3"},
                           {"z80-card-2", "z3.4"},
                           {"z80-card-2", "z3.5"},
                           {"z80-card-2", "z-peter"},
                           {"z80-card-2", "z3.2-ms7007"},
                           {"z80-card-2", "z3.4-ms7007"},
                           {"z80-card-2", "z3.5-ms7007"}};

} // namespace

TEST_CASE("Orion-128 monitors boot and their keyboards type (local)", "[orion128][local]") {
  for (const Boot& boot : kBoots) {
    DYNAMIC_SECTION(boot.monitor) {
      TestMachine machine("orion128", boot.model, {{"monitor", std::string(boot.monitor)}});
      machine.insert_file("romdisk", kOrdos);
      machine.run(200);
      CHECK(machine.lit_pixels() > 50);
      // Each letter shows as a picture of its own, and the same one each time.
      std::set<std::vector<std::uint8_t>> shapes;
      for (const std::string letter : {"D", "I", "R", "Q", "J", "3"}) {
        const auto before = machine.memory(kPicture, 0x3000);
        machine.type(letter);
        machine.run(4);
        const auto after = machine.memory(kPicture, 0x3000);
        std::vector<std::uint8_t> drawn;
        for (std::size_t at = 0; at < after.size(); ++at) {
          if (after[at] != before[at]) {
            drawn.push_back(after[at]);
          }
        }
        CHECK(drawn.size() >= 3);
        shapes.insert(drawn);
      }
      CHECK(shapes.size() == 6);
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("Orion-Pro ROMs boot to their menu, the Orion-128 and CP/M (local)", "[orion128][local]") {
  for (const char* monitor : {"pro1.0", "pro2.0", "pro2.1"}) {
    DYNAMIC_SECTION(monitor) {
      TestMachine machine("orion128", "orion-pro", {{"monitor", std::string(monitor)}});
      machine.run(300);
      CHECK(colours_of(machine).size() >= 3); // the red menu, its text and the border
      cores::testing::check_controls(machine);
    }
  }
  SECTION("the menu's Orion-128 starts the ROM disk's shell") {
    TestMachine machine("orion128", "orion-pro");
    machine.insert_file("romdisk", kRomDisk);
    machine.run(300);
    machine.press({"Key Down"});
    machine.press({"Key Down"});
    machine.press({"Key Enter"});
    machine.run(200);
    TestMachine plain("orion128", "orion-128");
    plain.insert_file("romdisk", kRomDisk);
    plain.run(300);
    CHECK(machine.memory(kPicture, 0x3000) == plain.memory(kPicture, 0x3000));
  }
}

TEST_CASE("Orion-128 picture timing (local)", "[orion128][local]") {
  TestMachine machine("orion128", "orion-128");
  // 312 lines of 64 us
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(1e6 / (312 * 64)));
  const auto video = machine.session().core().video();
  CHECK(video.width == 521);
  CHECK(video.height == 288);
}

TEST_CASE("Orion-128 processors run at their speed (local)", "[orion128][local]") {
  // LXI H,0; loop: INX H; JMP loop. The Z80's INC HL takes 6 cycles, the 8080's INX 5.
  const auto program = ordos_file(0x1000, {0x21, 0x00, 0x00, 0x23, 0xC3, 0x03, 0x10});
  const auto rate = [&](const char* model, const TestMachine::Sync& sync) {
    TestMachine machine("orion128", model, sync);
    machine.insert("program", program, "test.bru");
    machine.run(150);
    const auto count = [&] {
      for (const auto& value : machine.session().core().service<emu::Debuggable>()->registers()) {
        if (value.name == "HL") {
          return static_cast<int>(value.value);
        }
      }
      return 0;
    };
    const int before = count();
    machine.run(1);
    return (count() - before) & 0xFFFF;
  };
  (void)rate("orion-128", {}); // skips without firmware, which a CHECK takes for a failure
  CHECK(rate("orion-128", {}) == Catch::Approx(2.5e6 * 0.019968 / 15).margin(2));
  CHECK(rate("z80-card-2", {{"speed", std::string("2.5")}}) == Catch::Approx(2.5e6 * 0.019968 / 16).margin(2));
  CHECK(rate("z80-card-2", {{"speed", std::string("3.5")}}) == Catch::Approx(3.5e6 * 0.019968 / 16).margin(2));
  CHECK(rate("z80-card-2", {{"speed", std::string("5")}}) == Catch::Approx(5e6 * 0.019968 / 16).margin(2));
}

TEST_CASE("Orion-128 colour modes show the second plane (local)", "[orion128][local]") {
  // Writes a mode to &F800 and stops. The test puts &F0 in the first plane and &CC in the second, everywhere.
  const auto colours = [&](std::uint8_t mode) {
    TestMachine machine("orion128", "orion-128");
    machine.insert("program", ordos_file(0x1000, {0x3E, mode, 0x32, 0x00, 0xF8, 0xC3, 0x05, 0x10}), "test.bru");
    machine.run(150);
    auto* domain = machine.session().core().service<emu::MemoryDomains>()->find("RAM");
    for (std::uint32_t at = 0xC000; at < 0xF000; ++at) {
      domain->poke(at, 0xF0);
      domain->poke(at + 0x10000, 0xCC);
    }
    machine.run(2);
    const auto video = machine.session().core().video();
    const auto* line = video.pixels + static_cast<std::ptrdiff_t>(100) * video.pitch + 76;
    return std::vector<std::uint32_t>{line[0], line[2], line[4], line[6]};
  };
  using Four = std::vector<std::uint32_t>;
  (void)colours(0); // skips without firmware
  CHECK(colours(0) == Four{0xFF00C000, 0xFF00C000, 0xFF000000, 0xFF000000});
  CHECK(colours(1) == Four{0xFFC0C000, 0xFFC0C000, 0xFF00C0C0, 0xFF00C0C0});
  CHECK(colours(2) == Four{0xFF000000, 0xFF000000, 0xFF000000, 0xFF000000});
  CHECK(colours(4) == Four{0xFF0000C0, 0xFF00C000, 0xFFC00000, 0xFF000000});
  CHECK(colours(6) == Four{0xFFFF0000, 0xFFFF0000, 0xFFFF0000, 0xFFFF0000}); // ink and paper 12
}

TEST_CASE("Orion-128 tapes load through CH4, accelerated or not (local)", "[orion128][local]") {
  const auto path = kSoftware / "cass/xonix.rko";
  for (const char* model : {"orion-128", "z80-card-2"}) {
    DYNAMIC_SECTION(model) {
      std::uint64_t frames[2] = {};
      for (const bool accelerate : {false, true}) {
        INFO((accelerate ? "accelerated" : "in real time"));
        TestMachine machine("orion128", model, {{"accelerate", accelerate}});
        machine.insert_file("romdisk", kRomDisk);
        machine.insert_file("tape", path);
        machine.run(200);
        start_entry(machine, kCh4);
        machine.run(100);
        machine.type("A"); // read, and tune to the tape's speed
        machine.press({"Play Tape"}, 1, 0);
        const auto start = machine.session().core().counters().frame;
        REQUIRE(machine.run_until([&] { return !tape_playing(machine); }, 4000));
        frames[accelerate ? 1 : 0] = machine.session().core().counters().frame - start;
        machine.run(400); // CH4 adds the bytes up and copies them to the RAM disk
        const auto file = cores::testing::read_file(path);
        constexpr std::size_t kHeader = 0x4D;
        const std::size_t size = 16 + 0x1C90;
        CHECK(ram(machine, 0x10000 + kRamDisk, size) ==
              std::vector<std::uint8_t>(file.begin() + kHeader, file.begin() + kHeader + size));
      }
      CHECK(frames[1] * 3 < frames[0]);
    }
  }
}

TEST_CASE("Orion-128 games start from the program slot (local)", "[orion128][local]") {
  TestMachine machine("orion128", "orion-128");
  machine.insert_file("romdisk", kRomDisk);
  machine.insert_file("program", kSoftware / "cass/xonix.rko");
  machine.run(400);
  machine.press({"Key Enter"});
  machine.run(80);
  machine.press({"Key Enter"});
  machine.run(80);
  const auto before = machine.memory(kPicture, 0x3000);
  CHECK(colours_of(machine).size() >= 6);
  machine.press({"Key Down"}, 60, 0);
  CHECK(machine.memory(kPicture, 0x3000) != before);
}

TEST_CASE("Orion-128 AY answers its test program (local)", "[orion128][local]") {
  // Selects register 2 at &F73F, writes &5A at &F73E, reads it back to &1100.
  const auto program = ordos_file(0x1000, {0x3E, 0x02, 0x32, 0x3F, 0xF7, 0x3E, 0x5A, 0x32, 0x3E, 0xF7, //
                                           0x3A, 0x3F, 0xF7, 0x32, 0x00, 0x11, 0xC3, 0x10, 0x10});
  for (const char* model : {"orion-128", "z80-card-2"}) {
    for (const bool fitted : {false, true}) {
      TestMachine machine("orion128", model, {{"ay", fitted}});
      machine.insert("program", program, "test.bru");
      machine.run(150);
      CHECK(machine.peek(0x1100) == (fitted ? 0x5A : 0xFF));
    }
  }
}

TEST_CASE("Orion-128 disks boot, are listed and are written to (local)", "[orion128][local]") {
  const auto disk = kSoftware / "flop/disk1.odi";
  for (const char* model : {"orion-128", "z80-card-2"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("orion128", model);
      machine.insert_file("romdisk", kRomDisk);
      machine.insert_file("disk1", disk);
      machine.run(200);
      auto* bay = machine.session().core().service<emu::MediaBay>();
      const std::size_t slot = machine.slot("disk1");
      SECTION("DOS boots from it") {
        start_entry(machine, kDos);
        machine.run(400);
        const auto prompt = machine.memory(kPicture, 0x3000);
        machine.type("DIR\n");
        if (std::string_view(model) != "orion-128") {
          // DOS looks for a break as soon as it has shown a key. The Z80 gets there with the key still down, and then
          // waits in the ROM for the next one: it runs a key behind, and that key stops the list after a file.
          machine.run(100);
          machine.press({"Key Enter"});
        }
        machine.run(300);
        const auto listed = machine.memory(kPicture, 0x3000);
        int changed = 0;
        for (std::size_t at = 0; at < listed.size(); ++at) {
          changed += listed[at] != prompt[at] ? 1 : 0;
        }
        CHECK(changed > (std::string_view(model) == "orion-128" ? 1000 : 60));
        CHECK_FALSE(bay->written(slot, 0).has_value());
      }
      SECTION("ALT33 deletes a file on it") {
        start_entry(machine, kAlt33);
        machine.run(450);
        machine.press({"Key Down"}, 3, 8);
        machine.type("E", 3, 20);
        machine.type("Y", 3, 20);
        machine.run(300);
        const auto written = bay->written(slot, 0);
        REQUIRE(written.has_value());
        const auto original = cores::testing::read_file(disk);
        CHECK(written->image.size() == original.size());
        CHECK(written->image != original);
      }
    }
  }
}

TEST_CASE("Orion-128 states round-trip and replay (local)", "[orion128][local]") {
  for (const char* model : {"orion-128", "z80-card-2", "orion-pro"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("orion128", model);
      machine.insert_file("romdisk", kRomDisk);
      cores::testing::check_replay(machine, 500, [](int frame) -> std::vector<std::string> {
        const bool down = frame > 200 && (frame / 6) % 3 == 0;
        return down ? std::vector<std::string>{(frame / 18) % 3 == 0 ? "Key Enter" : "Key Down"}
                    : std::vector<std::string>{};
      });
    }
  }
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The ABC 800 family: every model boots, takes what is typed, keeps its frame's time, loads tapes in real time and
// accelerated, runs programs from its disks and replays.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;
using Sync = TestMachine::Sync;

const std::filesystem::path kSoftware = cores::testing::kLocalData / "abc";
constexpr std::array<const char*, 5> kModels = {"abc800c", "abc800m", "abc802", "abc806", "dtc"};
constexpr int kStartFrames = 200;

std::string control_of(char character) {
  switch (character) {
  case ' ':
    return "Key Space";
  case '\n':
    return "Key Return";
  default:
    return "Key " + std::string(1, character);
  }
}

void type(TestMachine& machine, std::string_view text) {
  constexpr std::string_view kShifted = "!\"#%&/()=?>*;:_";
  constexpr std::string_view kKeys = "123567890+<',.-";
  for (const char character : text) {
    const auto place = kShifted.find(character);
    if (place != std::string_view::npos) {
      machine.press_shifted("Key Shift", control_of(kKeys[place]));
    } else {
      machine.press({control_of(character)});
    }
  }
}

// The characters' memory as text; the ABC 800 C keeps its rows apart, and each is whole all the same.
std::string screen(TestMachine& machine) {
  std::string out;
  for (auto* domain : machine.session().core().service<emu::MemoryDomains>()->domains()) {
    if (domain->name() == "Character RAM") {
      for (std::uint64_t address = 0; address < domain->size(); ++address) {
        const int character = domain->peek(address) & 0x7F;
        out += character >= 0x20 ? static_cast<char>(character) : ' ';
      }
    }
  }
  return out;
}
bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

bool tape_playing(TestMachine& machine) { return machine.session().core().service<emu::TapeDeckStatus>()->playing(); }

Sync with_drives(const char* unit) { return {{"disk", std::string(unit)}}; }

} // namespace

TEST_CASE("ABC 800 models keep a 50 Hz frame and say what they are made of (local)", "[abc800]") {
  const auto* factory = cores::find_core("abc800");
  REQUIRE(factory != nullptr);
  CHECK(factory->info().year == 1981);
  CHECK(factory->presets().size() == 20);
  for (const char* model : kModels) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("abc800", model);
      const Rational rate = machine.session().core().refresh_rate();
      CHECK(static_cast<double>(rate.num) / static_cast<double>(rate.den) == Catch::Approx(49.8).epsilon(0.003));
      const auto video = machine.session().core().video();
      CHECK(video.width == 624);
      CHECK(video.height == (std::string_view(model) == "abc800c" ? 576 : 288));
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("ABC 800 models boot BASIC II and work a sum out (local)", "[abc800]") {
  for (const char* model : kModels) {
    for (const char* unit : {"none", "abc830", "abc832"}) {
      DYNAMIC_SECTION(model << ", drives: " << unit) {
        TestMachine machine("abc800", model, with_drives(unit));
        machine.run(kStartFrames);
        const int before = machine.lit_pixels();
        type(machine, "PRINT 1200+34\n");
        machine.run(20);
        INFO(screen(machine));
        CHECK(shows(machine, "1234"));
        if (model == kModels.back()) { // Facit's own ROM
          CHECK(shows(machine, "READY"));
          CHECK_FALSE(shows(machine, "ABC800"));
        }
        CHECK(machine.lit_pixels() > before);
      }
    }
  }
}

TEST_CASE("ABC 802 starts with 40 columns by its switch, ABC 806 with 544K (local)", "[abc800]") {
  const auto check = [](TestMachine& machine, std::string_view answer) {
    machine.run(kStartFrames);
    type(machine, "PRINT 1200+34\n");
    machine.run(20);
    INFO(screen(machine));
    CHECK(shows(machine, answer));
  };
  SECTION("ABC 802") {
    TestMachine machine("abc800", "abc802", {{"columns", std::string("40")}});
    check(machine, "1 2 3 4"); // each character takes two places
  }
  SECTION("ABC 806") {
    TestMachine machine("abc800", "abc806", {{"memory", std::string("544")}});
    check(machine, "1234");
  }
}

TEST_CASE("ABC 800 models draw high resolution dots (local)", "[abc800]") {
  for (const char* model : {"abc800c", "abc800m", "abc806"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("abc800", model);
      machine.run(kStartFrames);
      type(machine, "FGCTL 3\n");
      machine.run(20);
      const int before = machine.lit_pixels();
      type(machine, "FGFILL 100,100,3\n");
      machine.run(50);
      INFO(screen(machine));
      CHECK(machine.lit_pixels() > before + 1000);
    }
  }
}

TEST_CASE("ABC 800 models save a program on tape and load it again (local)", "[abc800][tape]") {
  for (const char* model : {"abc800c", "abc800m", "abc802"}) {
    DYNAMIC_SECTION(model) {
      TestMachine writer("abc800", model);
      writer.run(kStartFrames);
      auto* deck = writer.session().core().service<emu::TapeDeckStatus>();
      const auto blank = deck->blank_tape();
      REQUIRE(blank.has_value());
      writer.insert("tape", blank->image, "blank.csw");
      type(writer, "10 PRINT 1234+1\n20 REM SOMETHING LONGER TO SAVE\n");
      writer.press({"Record Tape"});
      type(writer, "SAVE CAS:PROV\n");
      INFO(screen(writer));
      REQUIRE(writer.run_until([&] { return deck->tape_recording(); }, 200));
      REQUIRE(writer.run_until([&] { return !deck->tape_recording(); }, 3000));
      const auto written = writer.session().core().service<emu::MediaBay>()->written(writer.slot("tape"), 0);
      REQUIRE(written.has_value());

      int frames[2] = {0, 0};
      for (int fast = 0; fast < 2; ++fast) {
        TestMachine machine("abc800", model, {{"accelerate_loaders", fast == 1}});
        machine.run(kStartFrames);
        machine.insert("tape", written->image, "prov.csw");
        machine.press({"Play Tape"});
        const auto first = machine.session().core().counters().frame;
        type(machine, "LOAD CAS:PROV\n");
        // (accelerated, it can be over before RETURN is let go)
        static_cast<void>(machine.run_until([&] { return tape_playing(machine); }, 30));
        REQUIRE(machine.run_until([&] { return !tape_playing(machine); }, 3000));
        frames[fast] = static_cast<int>(machine.session().core().counters().frame - first);
        machine.run(20);
        type(machine, "RUN\n");
        machine.run(20);
        INFO(screen(machine));
        CHECK(shows(machine, "1235"));
      }
      INFO("real time " << frames[0] << " frames, accelerated " << frames[1]);
      CHECK(frames[1] * 2 < frames[0]);
    }
  }
}

TEST_CASE("ABC 800 models list a disk, save on it and load that again (local)", "[abc800][disk]") {
  struct Disk {
    const char* unit;
    const char* name; // to BASIC
    const char* file;
  };
  constexpr Disk kDisks[] = {{"abc830", "MO0:", "abc830_flop/demo11/demo11.dsk"},
                             {"abc832", "MF0:", "abc832_flop/abc832/abc832.img"}};
  for (const char* model : kModels) {
    for (const Disk& disk : kDisks) {
      DYNAMIC_SECTION(model << " with " << disk.unit) {
        TestMachine machine("abc800", model, with_drives(disk.unit));
        machine.run(kStartFrames);
        machine.insert_file("disk0", kSoftware / disk.file);
        machine.run(50);
        type(machine, std::string("10 PRINT 1234+1\nSAVE ") + disk.name + "PROV\n");
        machine.run(400);
        INFO(screen(machine));
        const auto written = machine.session().core().service<emu::MediaBay>()->written(machine.slot("disk0"), 0);
        REQUIRE(written.has_value());
        type(machine, std::string("NEW\nLOAD ") + disk.name + "PROV\n");
        machine.run(300);
        type(machine, "RUN\n");
        machine.run(50);
        INFO(screen(machine));
        CHECK(shows(machine, "1235"));
      }
    }
  }
}

TEST_CASE("ABC 800 without drives names the ones a disk needs (local)", "[abc800][disk]") {
  TestMachine machine("abc800", "abc802");
  constexpr std::size_t kDoubleSided = 655'360;
  try {
    machine.insert("disk0", std::vector<std::uint8_t>(kDoubleSided, 0xE5), "x.img");
    FAIL("it was taken");
  } catch (const emu::MediaNeedsConfig& error) {
    CHECK(error.preset() == "abc802-abc832");
  }
}

TEST_CASE("ABC 800 models replay from a state (local)", "[abc800][determinism]") {
  const auto keys = [](int frame) -> std::vector<std::string> {
    if (frame % 20 == 5) {
      return {"Key A"};
    }
    return frame % 20 == 12 ? std::vector<std::string>{"Key Return"} : std::vector<std::string>{};
  };
  for (const char* model : kModels) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("abc800", model, with_drives("abc830"));
      machine.insert_file("disk0", kSoftware / "abc830_flop/demo11/demo11.dsk");
      cores::testing::check_replay(machine, 400, keys);
    }
  }
}

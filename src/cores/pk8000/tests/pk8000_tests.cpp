// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The PK8000: the picture's modes and the waits for it; and with the machine's own ROMs, that BASIC works, that tapes
// load and are written, that both kinds of disk start, and that states replay.

#include "cores/pk8000/picture.h"
#include "cores/pk8000/waits.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::pk8000::Picture;
using cores::testing::TestMachine;

const std::filesystem::path kSoftware = cores::testing::kLocalData / "vdp3/pk8000";
constexpr int kStartFrames = 150; // until BASIC takes a line

// Types on the machine's keys. The top row gives its digits with the shift.
void type(TestMachine& machine, std::string_view text) {
  constexpr int kHold = 4;
  constexpr int kGap = 4;
  for (const char character : text) {
    if (std::isdigit(static_cast<unsigned char>(character)) != 0) {
      machine.press_shifted("Key Shift", std::string("Key ") + character, kHold, kGap);
    } else if (character == '"') {
      machine.press({"Key 2"}, kHold, kGap);
    } else if (character == '+') {
      machine.press_shifted("Key Shift", "Key ;", kHold, kGap);
    } else if (character == '=') {
      machine.press_shifted("Key Shift", "Key -", kHold, kGap);
    } else {
      machine.type(std::string(1, character), kHold, kGap);
    }
  }
}

// The name must be as it is on the tape, and only Shift gives capitals.
void load_klad(TestMachine& machine) {
  type(machine, "CLOAD\"");
  for (const char* key : {"Key K", "Key L", "Key A", "Key D"}) {
    machine.press_shifted("Key Shift", key);
  }
  type(machine, "\"");
}

bool tape_playing(TestMachine& machine) { return machine.session().core().service<emu::TapeDeckStatus>()->playing(); }

bool in_memory(TestMachine& machine, std::string_view text) {
  auto* ram = machine.session().core().service<emu::MemoryDomains>()->find("RAM");
  REQUIRE(ram != nullptr);
  std::string bytes;
  bytes.reserve(0x10000);
  for (std::uint64_t address = 0; address < ram->size(); ++address) {
    bytes.push_back(static_cast<char>(ram->peek(address)));
  }
  return bytes.find(text) != std::string::npos;
}

} // namespace

TEST_CASE("PK8000 pictures in their four modes", "[pk8000]") {
  auto ram = std::make_unique<std::array<std::uint8_t, 0x10000>>();
  ram->fill(0);
  Picture picture(*ram);
  picture.reset();
  constexpr std::uint32_t kBlue = 0xFF0000A8;
  constexpr std::uint32_t kWhite = 0xFFFFFFFF;
  constexpr int kLeft = 4; // the first dot of a picture 256 wide
  constexpr int kTop = 48; // the picture's first line
  const auto pixel = [&](int x, int y) { return picture.pixels()[y * Picture::kWidth + x]; };
  const auto draw = [&] {
    picture.begin_frame();
    picture.run_to(Picture::kFrameStates);
  };

  SECTION("mode 1, a pair of colours to eight characters") {
    (*ram)[0x4000] = 9; // the first character's code, in the second page
    (*ram)[0x4800 + 9 * 8] = 0x80;
    picture.write_group_colours(1, 0x4F, 0);
    picture.write_colours(0x40, 0);
    picture.write_glyph_base(2, 0);
    picture.write_mode(0x40, 0);
    picture.write_enable(true, 0);
    draw();
    CHECK(pixel(kLeft, kTop) == kWhite);
    CHECK(pixel(kLeft + 1, kTop) == kBlue);
    CHECK(pixel(kLeft, kTop - 1) == kBlue); // the border
    CHECK(pixel(kLeft + 8, kTop) == 0xFF000000);
    // the colours can't be changed while the picture is on
    picture.write_group_colours(1, 0x11, 0);
    CHECK(picture.group_colours(1) == 0x4F);
  }
  SECTION("mode 0, the last character two dots wider") {
    (*ram)[39] = 1;
    (*ram)[0x0800 + 8] = 0xFF;
    picture.write_colours(0x4F, 0);
    picture.write_glyph_base(2, 0);
    picture.write_mode(0x20, 0);
    picture.write_enable(true, 0);
    draw();
    constexpr int kNarrowLeft = 18;
    CHECK(pixel(kNarrowLeft - 1, kTop) == 0xFF000000);
    CHECK(pixel(kNarrowLeft, kTop) == kBlue);
    CHECK(pixel(kNarrowLeft + 233, kTop) == kBlue);
    CHECK(pixel(kNarrowLeft + 234, kTop) == kWhite);
    CHECK(pixel(Picture::kWidth - 1, kTop) == kWhite);
  }
  SECTION("mode 2, a pair of colours to each line") {
    (*ram)[0x0100] = 2; // the second third's first place
    (*ram)[0x2000 + 0x0800 + 16 + 3] = 0x40;
    (*ram)[0x0800 + 16 + 3] = 0x4F;
    picture.write_pattern_base(0, 0);
    picture.write_colour_base(8, 0);
    picture.write_mode(0x10, 0);
    picture.write_enable(true, 0);
    draw();
    CHECK(pixel(kLeft + 1, kTop + 64 + 3) == kWhite);
    CHECK(pixel(kLeft, kTop + 64 + 3) == kBlue);
  }
  SECTION("mode 3, the border alone, changed within a line") {
    picture.write_mode(0x30, 0);
    picture.write_colours(0x40, 0);
    picture.begin_frame();
    const int state = 100 * Picture::kLineStates + 80;
    picture.write_colours(0xF0, state);
    picture.run_to(Picture::kFrameStates);
    constexpr int kLine = 100 - 23;
    CHECK(pixel(100, kLine) == kBlue);
    CHECK(pixel(200, kLine) == kWhite);
  }
}

TEST_CASE("PK8000 programs in ROM run with fewer waits than in RAM", "[pk8000]") {
  using cores::pk8000::wait_states;
  constexpr std::uint8_t kNop = 0x00;
  constexpr int kNopStates = 4;
  CHECK(wait_states(kNop, kNopStates, false, false) == 1);
  CHECK(wait_states(kNop, kNopStates, false, true) == 1);
  CHECK(wait_states(kNop, kNopStates, true, false) == 4);
  CHECK(wait_states(kNop, kNopStates, true, true) == 2);
  for (int opcode = 0; opcode < 256; ++opcode) {
    INFO("opcode " << opcode);
    const int waits = wait_states(static_cast<std::uint8_t>(opcode), 11, true, true);
    CHECK(waits >= 0);
    CHECK(waits < 32);
  }
}

TEST_CASE("PK8000 BASIC calculates (local)", "[pk8000][local]") {
  for (const char* model : {"hobby", "vesta"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("pk8000", model);
      // 308 lines of 64 us
      CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(50.73).epsilon(0.001));
      machine.run(kStartFrames);
      CHECK(machine.lit_pixels() > 500);
      type(machine, "POKE 40000,21+21\n");
      machine.run(20);
      CHECK(machine.peek(40000, "RAM") == 42);
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("PK8000 programs saved to tape load again (local)", "[pk8000][local]") {
  TestMachine machine("pk8000", "hobby");
  machine.run(kStartFrames);
  type(machine, "10 POKE 40000,99\nCSAVE\"T\"");
  machine.press({"Record Tape"}, 1, 0);
  machine.press({"Key Enter"});
  machine.run(1000);
  machine.press({"Stop Tape"}, 1, 1);
  machine.press({"Rewind Tape"}, 1, 1);
  type(machine, "NEW\nCLOAD\"T\"");
  machine.press({"Play Tape"}, 1, 0);
  machine.press({"Key Enter"});
  machine.run(1000);
  REQUIRE(machine.peek(40000, "RAM") != 99);
  type(machine, "RUN\n");
  machine.run(20);
  CHECK(machine.peek(40000, "RAM") == 99);
}

TEST_CASE("PK8000 tapes load, accelerated or not (local)", "[pk8000][local]") {
  std::vector<std::uint8_t> loaded[2];
  std::uint64_t frames[2] = {};
  for (const bool accelerate : {false, true}) {
    INFO((accelerate ? "accelerated" : "in real time"));
    TestMachine machine("pk8000", "hobby", {{"accelerate", accelerate}});
    machine.insert_file("tape", kSoftware / "programs/klad_cas__KLAD.CAS");
    machine.run(kStartFrames);
    load_klad(machine);
    machine.press({"Play Tape"}, 1, 0);
    machine.press({"Key Enter"});
    const auto start = machine.session().core().counters().frame;
    REQUIRE(machine.run_until([&] { return !tape_playing(machine); }, 9000));
    const int index = accelerate ? 1 : 0;
    frames[index] = machine.session().core().counters().frame - start;
    machine.run(100);
    constexpr std::uint16_t kProgram = 0x4001;
    constexpr std::size_t kSize = 0x2000;
    auto* ram = machine.session().core().service<emu::MemoryDomains>()->find("RAM");
    REQUIRE(ram != nullptr);
    for (std::size_t offset = 0; offset < kSize; ++offset) {
      loaded[index].push_back(ram->peek(kProgram + offset));
    }
    CHECK(loaded[index][0] == 0x07); // as the file begins
    CHECK(loaded[index][1] == 0x40);
  }
  CHECK((loaded[0] == loaded[1]));
  CHECK(frames[1] < frames[0]);
}

TEST_CASE("PK8000 CP/M starts from a card (local)", "[pk8000][local]") {
  TestMachine machine("pk8000", "hobby");
  machine.insert_file("hdd", kSoftware / "disks/emu80-cf.img");
  machine.run(500);
  CHECK(machine.lit_pixels() > 100); // its name and the prompt
  machine.press({"Key D"});
  machine.press({"Key I"});
  machine.press({"Key R"});
  machine.press({"Key Enter"});
  CHECK(machine.run_until([&] { return in_memory(machine, "TETRIS"); }, 1500)); // the directory has been read
  CHECK(machine.lit_pixels() > 5000);
  cores::testing::check_replay(machine, 120, [](int frame) {
    return frame % 20 < 5 ? std::vector<std::string>{"Key D"} : std::vector<std::string>{};
  });
}

TEST_CASE("PK8000 disks start (local)", "[pk8000][local]") {
  constexpr std::size_t kSize = 819200;
  std::vector<std::uint8_t> image(kSize, 0xE5);
  // The ROM reads the first sector to &DF80 and goes to the address in its bytes 1 and 2.
  constexpr std::array<std::uint8_t, 11> kBoot = {
      0xC3, 0x83, 0xDF, // JMP DF83
      0x3E, 0x5A,       // MVI A,5A
      0x32, 0x00, 0x90, // STA 9000
      0xC3, 0x88, 0xDF, // JMP DF88
  };
  std::ranges::copy(kBoot, image.begin());
  TestMachine machine("pk8000", "hobby", {{"interface", std::string("disks")}});
  machine.insert("disk1", image, "boot.fdd");
  CHECK(machine.run_until([&] { return machine.peek(0x9000, "RAM") == 0x5A; }, 1000));
}

TEST_CASE("PK8000 the Sura's own disk starts its file manager, and a game from it (local)", "[pk8000][local]") {
  TestMachine machine("pk8000", "hobby");
  machine.insert_file("disk1", cores::testing::kLocalData / "pk8000/sura-disks/DISK1.TD0");
  CHECK(machine.run_until([&] { return in_memory(machine, "XONIX"); }, 1000)); // the directory has been read
  machine.run(300);
  CHECK(machine.lit_pixels() > 1000);
  const auto manager = machine.picture();
  type(machine, "XONIX\n");
  machine.run(600);
  CHECK(machine.picture() != manager);
}

TEST_CASE("PK8000 games play on and replay (local)", "[pk8000][local]") {
  TestMachine machine("pk8000", "hobby");
  machine.insert_file("tape", kSoftware / "programs/klad_cas__KLAD.CAS");
  machine.run(kStartFrames);
  load_klad(machine);
  machine.press({"Play Tape"}, 1, 0);
  machine.press({"Key Enter"});
  REQUIRE(machine.run_until([&] { return !tape_playing(machine); }, 9000));
  machine.run(60);
  type(machine, "RUN\n");
  machine.run(300);
  CHECK(machine.lit_pixels() > 500);
  cores::testing::check_replay(machine, 400, [](int frame) {
    return frame % 50 < 25 ? std::vector<std::string>{"P1 Right"} : std::vector<std::string>{"Key Space"};
  });
}

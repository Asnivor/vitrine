// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Tiki 100: its picture's modes and scroll, its ROMs start, its disks run, and states replay.

#include "cores/shared/tests/test_machine.h"
#include "cores/tiki100/video.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;
using cores::tiki100::Video;

constexpr int kStartFrames = 150;
constexpr int kDiskFrames = 900; // to start from a disk

std::filesystem::path tosec(std::string_view set, const std::string& title) {
  return cores::testing::kLocalData / "z80eu/tosec-x" / ("Tiki Data Kontiki-100 & Tiki-100 - " + std::string(set)) /
         title / (title + ".dsk");
}
const std::string kGames = "Games (TOSEC-v2021-07-25)";
const std::string kSystems = "Operating Systems (TOSEC-v2011-05-13)";

} // namespace

TEST_CASE("Tiki 100 picture: modes, colours and scroll", "[tiki100]") {
  auto video = std::make_unique<Video>();
  video->power_on();
  const auto dot = [&](int x, int y) {
    const auto view = video->view();
    return view.pixels[static_cast<std::ptrdiff_t>(y) * view.pitch + x];
  };
  // the palette takes inverted colours
  constexpr std::uint8_t kLight = 0x00;
  constexpr std::uint8_t kDark = 0xFF;
  constexpr std::uint8_t kCyan = 0xE0;
  const auto set_colour = [&](int entry, std::uint8_t colour) {
    // an entry takes the register's colour at the end of every line with bit 7 of the mode set
    video->set_colour(colour);
    video->set_mode(0, static_cast<std::uint8_t>(0x80 | entry));
    video->end_frame();
  };
  video->set_scroll(0, 0);
  for (int entry = 0; entry < 16; ++entry) {
    set_colour(entry, entry % 2 != 0 ? kLight : kDark); // as the monitor sets them for one bit a pixel
  }

  // 1024 dots of one bit: the lowest is the leftmost
  video->write(0, 0, 0x02);
  video->set_mode(0, 0x10);
  video->end_frame();
  const auto light = dot(1, 0);
  const auto dark = dot(0, 0);
  CHECK(light == 0xFFFFFFFF);
  CHECK(dark == 0xFF000000);
  CHECK(dot(2, 0) == dark);
  // 512 pixels of two bits
  set_colour(2, kCyan);
  video->set_mode(0, 0x20);
  video->end_frame();
  CHECK(dot(0, 0) == 0xFF00FFFF);
  CHECK(dot(1, 0) == 0xFF00FFFF);
  CHECK(dot(2, 0) == dark);

  // the scroll register names the picture's first line
  video->write(0, 5 * 128, 0xFF);
  video->set_mode(0, 0x10);
  video->set_scroll(0, 5);
  video->end_frame();
  CHECK(dot(0, 0) == light);
  CHECK(dot(7, 0) == light);
  CHECK(dot(0, 1) == dark);
}

TEST_CASE("Tiki 100: every ROM starts and draws", "[tiki100]") {
  const auto starts = [](const std::string& model, const TestMachine::Sync& sync) {
    TestMachine machine("tiki100", model, sync);
    machine.run(kStartFrames);
    INFO(model);
    CHECK(machine.lit_pixels() > 200);
    CHECK(machine.session().core().video().width == 1024);
    CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(4e6 / (312 * 256)));
  };
  SECTION("Kontiki 100") {
    starts("kontiki100", {});
  }
  SECTION("Tiki 100") {
    starts("tiki100", {});
  }
  SECTION("Tiki 100, 1.35") {
    starts("tiki100", {{"rom", "1.35"}});
  }
}

TEST_CASE("Tiki 100: controls", "[tiki100]") {
  TestMachine machine("tiki100", "tiki100");
  cores::testing::check_controls(machine);
}

TEST_CASE("Tiki 100: disks of every size start", "[tiki100]") {
  const auto starts = [](const std::filesystem::path& disk) {
    TestMachine machine("tiki100", "tiki100");
    machine.insert_file("disk1", disk);
    machine.run(kDiskFrames);
    INFO(disk.string());
    // the system copied itself to the top of the memory: a jump to its warm start is at 0, and to its calls at 5
    CHECK(machine.peek(0, "RAM") == 0xC3);
    CHECK(machine.peek(5, "RAM") == 0xC3);
    CHECK(machine.lit_pixels() > 200);
  };
  SECTION("200K") {
    starts(tosec(kSystems, "KPM v1.17 (19xx)(Orkim Data)(NO)"));
  }
  SECTION("400K") {
    starts(tosec(kSystems, "TIKO-Kjerne v4.01 (19xx)(Tiki Data)(NO)"));
  }
  SECTION("90K, single density") {
    starts(tosec("Applications (TOSEC-v2011-05-13)", "Kontiki-BASIC v1.1 (1982)(Russell, R.T.)"));
  }
}

TEST_CASE("Tiki 100: KP/M answers a typed line", "[tiki100]") {
  TestMachine machine("tiki100", "tiki100");
  machine.insert_file("disk1", tosec(kSystems, "KPM v1.17 (19xx)(Orkim Data)(NO)"));
  machine.run(kDiskFrames);
  const int before = machine.lit_pixels();
  for (const char* key : {"Key D", "Key I", "Key R", "Key Return"}) {
    machine.press({key});
  }
  machine.run(200);
  CHECK(machine.lit_pixels() > before * 2); // the disk's files
}

TEST_CASE("Tiki 100: what the system's terminal program sends is printed", "[tiki100][printer]") {
  TestMachine machine("tiki100", "tiki100");
  machine.insert_file("disk1", tosec(kSystems, "KPM v1.17 (19xx)(Orkim Data)(NO)"));
  machine.run(kDiskFrames);
  for (const char* key : {"Key T", "Key E", "Key R", "Key M", "Key I", "Key N", "Key A", "Key L", "Key Return"}) {
    machine.press({key});
  }
  machine.run(300);
  const auto* printer = machine.session().core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  std::string printed;
  for (const char* key : {"Key H", "Key E", "Key J"}) {
    for (int frame = 0; frame < 30; ++frame) {
      if (frame < 4) {
        machine.press({key}, 1, 0);
      } else {
        machine.run(1);
      }
      printed.append(printer->printed().begin(), printer->printed().end());
    }
  }
  CHECK(printed == "hej");
}

TEST_CASE("Tiki 100: the system's terminal program shows a file from a computer on the serial port (local)",
          "[tiki100][serial][local]") {
  TestMachine machine("tiki100", "tiki100");
  machine.insert_file("disk1", tosec(kSystems, "KPM v1.17 (19xx)(Orkim Data)(NO)"));
  machine.run(kDiskFrames);
  machine.type_script("tiki100", "TERMINAL\n~300");
  const auto before = machine.picture();
  std::string text;
  for (int line = 1; line <= 20; ++line) {
    text += "LINE " + std::to_string(line) + " CAME BY CABLE\n";
  }
  machine.insert("serial", std::vector<std::uint8_t>(text.begin(), text.end()), "cable.txt");
  machine.run(1500);
  CHECK(machine.rows_changed(before) > 20 * 7); // twenty lines of text, and not only the cursor
}

TEST_CASE("Tiki 100: states replay", "[tiki100]") {
  TestMachine machine("tiki100", "tiki100");
  machine.insert_file("disk1", tosec(kGames, "Tiki-Invaders v2 (1985)(Oyhus, Kim G.S.)(NO)"));
  cores::testing::check_replay(machine, 1000, [](int frame) -> std::vector<std::string> {
    if (frame % 50 < 5) {
      return {"Key Space"};
    }
    return {};
  });
}

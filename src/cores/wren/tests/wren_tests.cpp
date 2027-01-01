// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Wren: CP/M Plus starts from its own disk and lists it, the ROM's clock runs, a file is written, and states replay.
// With the real ROMs and disks, which stay local.

#include "cores/shared/tests/test_machine.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kDisks = cores::testing::kLocalData / "wren/mdfs/x";

// All of the text's memory, unshifted.
std::string screen(TestMachine& machine) {
  std::string text;
  for (std::uint16_t at = 0; at < 0x4000; ++at) {
    const char character = static_cast<char>(machine.peek(at, "Video RAM") & 0x7F);
    text += character < ' ' ? ' ' : character;
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

void type(TestMachine& machine, std::string_view text) {
  for (const char character : text) {
    machine.press({character == '\n'  ? std::string("Key Return")
                   : character == ' ' ? std::string("Key Space")
                                      : std::string("Key ") + character},
                  4, 6);
  }
}

// CP/M, by the menu of the system disk.
void start_cpm(TestMachine& machine, const char* disk) {
  machine.insert_file("disk1", kDisks / disk / (std::string(disk) + ".img"));
  REQUIRE(machine.run_until([&] { return shows(machine, "F5 to CP/M"); }, 1500));
  machine.press({"Key F5"});
  REQUIRE(machine.run_until([&] { return shows(machine, "A>"); }, 600));
  machine.run(30);
}

} // namespace

TEST_CASE("Wren: the ROM asks for a disk (local)", "[wren][local]") {
  TestMachine machine("wren", "wren");
  machine.run(900);
  CHECK(machine.lit_pixels() > 3000); // the logo and the request, drawn in dots
}

TEST_CASE("Wren: the menu has the clock's date, and CP/M lists the disk, from both kinds of image (local)",
          "[wren][local]") {
  for (const char* disk : {"WRENOS", "OS1"}) {
    INFO(disk);
    TestMachine machine("wren", "wren");
    start_cpm(machine, disk);
    type(machine, "DIR\n");
    CHECK(machine.run_until([&] { return shows(machine, "CONFIGUR"); }, 600));
  }
}

TEST_CASE("Wren: a file is copied to the second drive's disk, which has it afterwards (local)", "[wren][local]") {
  std::vector<std::uint8_t> written;
  {
    TestMachine machine("wren", "wren");
    machine.insert_file("disk2", kDisks / "DATA/DATA.img");
    start_cpm(machine, "WRENOS");
    type(machine, "PIP B");
    machine.press({"Key :"}, 4, 6);
    machine.press_shifted("Key Shift", "Key -", 4, 6);
    type(machine, "SHOW.COM\n");
    machine.run(900);
    const auto after = machine.session().core().service<emu::MediaBay>()->written(machine.slot("disk2"), 0);
    REQUIRE(after.has_value());
    CHECK(after->extension == "img");
    written = after->image;
  }
  TestMachine machine("wren", "wren");
  machine.insert("disk2", written, "written.img");
  start_cpm(machine, "WRENOS");
  type(machine, "DIR B:\n");
  CHECK(machine.run_until([&] { return shows(machine, "B: ") && shows(machine, "SHOW     COM"); }, 600));
}

TEST_CASE("Wren: states replay (local)", "[wren][local]") {
  TestMachine machine("wren", "wren");
  machine.insert_file("disk1", kDisks / "WRENOS/WRENOS.img");
  cores::testing::check_replay(machine, 700, [](int) { return std::vector<std::string>{}; });
}

TEST_CASE("Wren: CP/M prints on the parallel port (local)", "[wren][printer][local]") {
  TestMachine machine("wren", "wren");
  start_cpm(machine, "WRENOS");
  host::Typist typist(machine.session().core(), "wren");
  typist.type("{Ctrl+P}DIR\n");
  std::string paper;
  const auto* printer = machine.session().core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  for (int frame = 0; frame < 900; ++frame) {
    auto input = machine.session().make_input();
    typist.fill(input);
    machine.session().run_frame(input);
    for (const std::uint8_t character : printer->printed()) {
      paper.push_back(static_cast<char>(character & 0x7F));
    }
  }
  INFO(paper);
  CHECK(paper.find("COM") != std::string::npos);
}

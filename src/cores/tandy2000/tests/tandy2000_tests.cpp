// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Tandy 2000, with local firmware and media: the ROM's own picture, MS-DOS from its disk to a prompt that answers
// what is typed, the controls, and a run that is deterministic.

#include "cores/shared/tests/test_machine.h"
#include "cores/tandy2000/video.h"
#include "host/typing/typist.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

constexpr const char* kCore = "tandy2000";
constexpr const char* kModel = "tandy2000";
const std::filesystem::path kDisks = cores::testing::kLocalData / "x86b/tandy2000/disks";
const std::filesystem::path kDos = kDisks / "t2kdos/t2kdos.td0";
const std::filesystem::path kWordStar = kDisks / "wordstar/wdstar1.td0";

// Whether the words are on the screen: a character is every second byte of the memory, wherever the text is put.
bool on_screen(TestMachine& machine, std::string_view words) {
  auto* memory = machine.session().core().service<emu::MemoryDomains>()->find("RAM");
  REQUIRE(memory != nullptr);
  std::vector<std::uint8_t> bytes(memory->size());
  for (std::size_t at = 0; at < bytes.size(); ++at) {
    bytes[at] = memory->peek(at);
  }
  for (std::size_t at = 0; at + 2 * words.size() <= bytes.size(); ++at) {
    std::size_t same = 0;
    while (same < words.size() && bytes[at + 2 * same] == static_cast<std::uint8_t>(words[same])) {
      ++same;
    }
    if (same == words.size()) {
      return true;
    }
  }
  return false;
}

// Looks every half second, for at most `frames`.
bool wait_for(TestMachine& machine, std::string_view words, int frames) {
  constexpr int kStep = 30;
  for (int frame = 0; frame < frames; frame += kStep) {
    if (on_screen(machine, words)) {
      return true;
    }
    machine.run(kStep);
  }
  return on_screen(machine, words);
}

void type(TestMachine& machine, std::string_view script, int after) {
  host::Typist typist(machine.session().core(), kCore);
  typist.type(script);
  while (typist.busy()) {
    auto input = machine.session().make_input();
    typist.fill(input);
    machine.session().run_frame(input);
  }
  machine.run(after);
}

// A machine with MS-DOS at its prompt: the date and the time are passed by with Enter.
void start_dos(TestMachine& machine) {
  machine.insert_file("drive_a", kDos);
  REQUIRE(wait_for(machine, "Enter new date", 3000));
  type(machine, "\n~60\n~60", 120);
  REQUIRE(wait_for(machine, "A>", 900));
}

} // namespace

// The figures and tables of the CRT9021's data sheet, for the standard chip.
TEST_CASE("Tandy 2000: the CRT9021's underline and graphics modes", "[tandy2000]") {
  using cores::tandy2000::Video;
  Video video;
  video.write_palette(4, 0);
  video.write_palette(5, 0x0F);
  constexpr int kLinesPerRow = 0x08, kStart = 0x15, kCursorRow = 0x18;
  video.write(kLinesPerRow, 15);
  video.write(kCursorRow, 1);
  video.write(kStart, 0);
  video.shapes()[(0x41 << 4) + 2] = 0x3C;
  // one character, and its 16 lines of eight dots
  std::int64_t now = 0;
  const auto cell = [&](std::uint8_t character, std::uint8_t attributes) {
    std::vector<std::uint8_t> memory(0x20000);
    memory[0] = character;
    memory[1] = attributes;
    now += 2 * Video::kFrameClocks;
    video.run_to(now, memory);
    std::vector<std::string> lines;
    const std::uint32_t paper = video.picture()[0];
    for (int y = 0; y < 16; ++y) {
      std::string line;
      for (int x = 0; x < 8; ++x) {
        const auto at = static_cast<std::size_t>((Video::kBorderY + y) * Video::pitch() + Video::kBorderX + x);
        line += video.picture()[at] == paper ? '.' : '#';
      }
      lines.push_back(line);
    }
    return lines;
  };
  constexpr std::uint8_t kWide = 0x00, kPlain = 0x08, kThin = 0x10, kUnderlined = 0x18;

  auto lines = cell(0x41, kPlain);
  CHECK(lines[2] == "..####..");
  CHECK(lines[11] == "........");
  lines = cell(0x41, kUnderlined);
  CHECK(lines[2] == "..####..");
  CHECK(lines[11] == "########");

  lines = cell(0x81, kWide); // the first block on the left, the last on the right
  CHECK(lines[2] == "####....");
  CHECK(lines[3] == "........");
  CHECK(lines[8] == "........");
  CHECK(lines[9] == "....####");
  CHECK(lines[15] == "....####");

  lines = cell(0x0F, kThin); // the cross in the middle
  CHECK(lines[0] == "....#...");
  CHECK(lines[5] == "########");
  CHECK(lines[15] == "....#...");
  lines = cell(0xB0, kThin); // the left and the two whole lines
  CHECK(lines[0] == "########");
  CHECK(lines[1] == "#.......");
  CHECK(lines[11] == "########");
}

TEST_CASE("Tandy 2000: the ROM draws its picture without a disk (local)", "[tandy2000][local]") {
  TestMachine machine(kCore, kModel);
  machine.run(600);
  CHECK(machine.lit_pixels() > 150); // "Memory Size = 256K" and the cursor
  CHECK(machine.session().core().video().height == 424);
}

TEST_CASE("Tandy 2000: MS-DOS starts from its disk and answers DIR (local)", "[tandy2000][disk][local]") {
  TestMachine machine(kCore, kModel);
  start_dos(machine);
  type(machine, "DIR\n", 300);
  CHECK(on_screen(machine, "SHIPTRAK"));
  CHECK(on_screen(machine, "bytes free"));
}

TEST_CASE("Tandy 2000: the keys make their characters at the prompt (local)", "[tandy2000][disk][local]") {
  TestMachine machine(kCore, kModel);
  start_dos(machine);
  for (const std::string line :
       {"rem abcdefghijklmnopqrstuvwxyz", "rem 0123456789", "rem -=/,.;'[]", "rem !@#$%&*()_+?:"}) {
    type(machine, line, 30);
    INFO(line);
    CHECK(on_screen(machine, line));
    type(machine, "\n", 60);
  }
}

TEST_CASE("Tandy 2000: with 896K MS-DOS finds the memory (local)", "[tandy2000][disk][local]") {
  TestMachine machine(kCore, kModel, {{"memory", std::string("896")}});
  start_dos(machine);
  type(machine, "CHKDSK\n", 600);
  CHECK(on_screen(machine, "bytes total memory"));
}

TEST_CASE("Tandy 2000: a second disk can be read (local)", "[tandy2000][disk][local]") {
  TestMachine machine(kCore, kModel);
  start_dos(machine);
  machine.insert_file("drive_b", kWordStar);
  type(machine, "DIR B:\n", 400);
  CHECK(on_screen(machine, "WINSTALL"));
}

TEST_CASE("Tandy 2000: a run replays from a savestate halfway (local)", "[tandy2000][local]") {
  TestMachine machine(kCore, kModel);
  machine.insert_file("drive_a", kDos);
  cores::testing::check_replay(machine, 600, [](int) { return std::vector<std::string>{}; });
}

TEST_CASE("Tandy 2000: the bindings and the on-screen keys are the controller's (local)", "[tandy2000][local]") {
  TestMachine machine(kCore, kModel);
  cores::testing::check_controls(machine);
}

TEST_CASE("Tandy 2000: MS-DOS prints to the parallel port (local)", "[tandy2000][disk][local][printer]") {
  TestMachine machine(kCore, kModel);
  start_dos(machine);
  auto* printer = machine.session().core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  host::Typist typist(machine.session().core(), kCore);
  typist.type("echo hello>prn\n");
  std::string printed;
  for (int frame = 0; frame < 900; ++frame) {
    auto input = machine.session().make_input();
    typist.fill(input);
    machine.session().run_frame(input);
    printed.append(printer->printed().begin(), printer->printed().end());
  }
  CHECK(printed.find("hello") != std::string::npos);
}

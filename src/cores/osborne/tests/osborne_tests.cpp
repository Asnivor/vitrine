// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Osborne 1: each ROM starts (local firmware), CP/M starts from single and double density disks and answers typed
// commands, programs run, a disk keeps what was written on it, and a run is deterministic (local media).

#include "cores/cpm/tests/cpm_test_support.h"
#include "cores/osborne/keyboard.h"

#include <catch2/generators/catch_generators.hpp>

#include <algorithm>

using namespace vitrine;
using namespace vitrine::cores::cpm_test;

namespace {

constexpr const char* kCore = "osborne";
const std::filesystem::path kDisks = kMedia / "mame-sl/osborne1/osborne1";
const std::filesystem::path kSystemDisk = kDisks / "cpm22/os1syss.td0";

// The screen's memory as text: 32 rows of 128 columns, one after another with a line's end between.
std::string screen(host::Session& session) {
  auto* ram = domain(session, "RAM");
  std::string text;
  for (std::uint64_t row = 0; row < 32; ++row) {
    for (std::uint64_t column = 0; column < 128; ++column) {
      const auto code = ram->peek(0xF000 + row * 128 + column) & 0x7F;
      text += code < 0x20 ? '.' : static_cast<char>(code);
    }
    text += '\n';
  }
  return text;
}

bool shows(host::Session& session, std::string_view text) { return screen(session).find(text) != std::string::npos; }

bool ready() { return have_firmware(kCore) && std::filesystem::exists(kSystemDisk); }

// Whether CP/M's prompt comes. The system disks start HELP by themselves, which Escape ends.
bool prompts(host::Session& session) {
  if (!run_until(session, 60, [&] { return shows(session, "A>") || shows(session, "to run CP/M"); })) {
    return false;
  }
  if (shows(session, "to run CP/M")) {
    type(session, kCore, "{Esc}");
  }
  return run_until(session, 30, [&] { return shows(session, "A>"); });
}

// A machine with a disk in drive A that has been started: RETURN at the ROM's "Insert disk in Drive A".
std::unique_ptr<host::Session> start_cpm(const std::filesystem::path& disk, Settings settings = {}) {
  auto session = boot(kCore, settings);
  insert(*session, 0, disk);
  run(*session, 120);
  type(*session, kCore, "\n", 60);
  return session;
}

} // namespace

TEST_CASE("Osborne: the frame rate is 60 Hz", "[osborne]") {
  if (!have_firmware(kCore)) {
    SKIP("the Osborne's ROMs are not in tests/data/local/firmware");
  }
  const auto session = boot(kCore);
  CHECK(session->core().refresh_rate().to_double() == 60.0);
}

TEST_CASE("Osborne: every ROM starts and asks for a disk (local)", "[osborne][local]") {
  if (!have_firmware(kCore, true)) {
    SKIP("the Osborne's ROMs are not in tests/data/local/firmware");
  }
  for (const char* rom : {"1.4", "1.43", "1.44"}) {
    for (const char* screen_pac : {"false", "true"}) {
      INFO(rom << " " << screen_pac);
      const auto session = boot(kCore, {{"rom", rom}, {"screen_pac", screen_pac}});
      run(*session, 120);
      CHECK(shows(*session, "OSBORNE 1"));
      CHECK(shows(*session, "Drive A"));
      CHECK(colours(*session) == 3); // black, and characters bright and dim
    }
  }
}

TEST_CASE("Osborne: a run is deterministic and a savestate halfway replays it (local)", "[osborne][local]") {
  if (!ready()) {
    SKIP("the Osborne's ROMs or its system disk are not in tests/data/local");
  }
  check_deterministic([] { return start_cpm(kSystemDisk); }, 600);
}

TEST_CASE("Osborne: CP/M starts and answers a typed command (local)", "[osborne][disk][local]") {
  if (!ready()) {
    SKIP("the Osborne's ROMs or its system disk are not in tests/data/local");
  }
  const auto session = start_cpm(kSystemDisk);
  REQUIRE(prompts(*session));
  type(*session, kCore, "DIR\n", 300);
  INFO(screen(*session));
  CHECK(shows(*session, "A>dir")); // the keys send small letters
  CHECK(shows(*session, "PIP"));
}

TEST_CASE("Osborne: a printer on the serial port, and on the IEEE one (local)", "[osborne][disk][local]") {
  const char* device = GENERATE("CRT:", "LPT:"); // the serial port; a parallel printer
  CAPTURE(device);
  if (!ready()) {
    SKIP("the Osborne's ROMs or its system disk are not in tests/data/local");
  }
  const auto session = start_cpm(kSystemDisk);
  REQUIRE(prompts(*session));
  type(*session, kCore, std::string("STAT LST:=") + device + "\n", 300);
  const auto* printer = session->core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  std::string paper;
  host::Typist typist(session->core(), kCore);
  typist.type("{Ctrl+P}DIR\n"); // CP/M copies the screen to the printer
  for (int frame = 0; frame < 900; ++frame) {
    auto input = session->make_input();
    typist.fill(input);
    session->run_frame(input);
    for (const auto character : printer->printed()) {
      paper += static_cast<char>(character & 0x7F);
    }
  }
  INFO(screen(*session));
  INFO(paper);
  CHECK(paper.find("PIP") != std::string::npos);
}

TEST_CASE("Osborne: every key reaches the matrix (local)", "[osborne][local]") {
  if (!have_firmware(kCore)) {
    SKIP("the Osborne's ROMs are not in tests/data/local/firmware");
  }
  const auto session = boot(kCore);
  run(*session, 30);
  auto* bus = domain(*session, "System Bus");
  for (std::size_t line = 0; line < cores::osborne::kMatrix.keys.size(); ++line) {
    for (std::size_t bit = 0; bit < 8; ++bit) {
      const char* name = cores::osborne::kMatrix.keys[line][bit];
      if (name == nullptr) {
        continue;
      }
      INFO(name);
      const auto button = session->controller().find_button(name);
      REQUIRE(button.has_value());
      auto input = session->make_input();
      input.set_pressed(*button, true);
      session->run_frame(input);
      // the matrix is in front of the RAM while the ROM is, which is all the time here
      CHECK((bus->peek(0x2200 + (std::uint64_t{1} << line)) & (1u << bit)) == 0);
      run(*session, 1);
    }
  }
}

TEST_CASE("Osborne: every key of the matrix is on the on-screen keyboard (local)", "[osborne][local]") {
  if (!have_firmware(kCore)) {
    SKIP("the Osborne's ROMs are not in tests/data/local/firmware");
  }
  std::set<std::string> shown;
  for (const auto& row : cores::osborne::keyboard_rows()) {
    for (const auto& key : row.keys) {
      shown.insert(key.control);
    }
  }
  for (const auto& line : cores::osborne::kMatrix.keys) {
    for (const char* name : line) {
      if (name != nullptr) {
        INFO(name);
        CHECK(shown.count(name) == 1);
      }
    }
  }
}

TEST_CASE("Osborne: a file saved on a double-density disk is still there (local)", "[osborne][disk][local]") {
  const auto system = kDisks / "cpm22/cpm22a/os1sysd.td0";
  if (!ready() || !std::filesystem::exists(system)) {
    SKIP("the Osborne's ROMs or its double-density system disk are not in tests/data/local");
  }
  const auto session = start_cpm(system);
  REQUIRE(prompts(*session));
  type(*session, kCore, "SAVE 4 KEPT.TXT\n", 600);
  const auto written = session->core().service<emu::MediaBay>()->written(0, 0);
  REQUIRE(written.has_value());
  INFO(written->note);
  REQUIRE_FALSE(written->image.empty());

  auto again = boot(kCore);
  again->insert_media(0, written->image, "saved." + written->extension);
  run(*again, 120);
  type(*again, kCore, "\n", 60);
  REQUIRE(prompts(*again));
  type(*again, kCore, "DIR KEPT.*\n", 300);
  INFO(screen(*again));
  CHECK(shows(*again, "KEPT"));
}

TEST_CASE("Osborne: a .COM program gets a disk of its own, and rings the bell (local)", "[osborne][disk][local]") {
  if (!ready()) {
    SKIP("the Osborne's ROMs or its system disk are not in tests/data/local");
  }
  const auto session = start_cpm(kSystemDisk);
  REQUIRE(prompts(*session));
  // LD DE,text / LD C,9 / JP 5: it prints a line and returns
  std::vector<std::uint8_t> program = {0x11, 0x08, 0x01, 0x0E, 0x09, 0xC3, 0x05, 0x00};
  for (const char c : std::string_view("IT RUNS\x07\x07\x07$")) { // and rings the bell
    program.push_back(static_cast<std::uint8_t>(c));
  }
  session->insert_media(1, program, "HELLO.COM");
  type(*session, kCore, "B:HELLO\n");
  int loudest = 0;
  const auto idle = session->make_input();
  for (int frame = 0; frame < 600; ++frame) {
    session->run_frame(idle);
    for (const auto sample : session->core().audio().samples) {
      loudest = std::max(loudest, sample < 0 ? -int{sample} : int{sample});
    }
  }
  INFO(screen(*session));
  CHECK(shows(*session, "IT RUNS"));
  CHECK(loudest > 500);
}

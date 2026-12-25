// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Epson QX-10: it starts (local firmware), CP/M and Valdocs start from their own disks, typed commands are
// answered, a disk keeps what was written on it, and a run is deterministic (local media).

#include "cores/cpm/tests/cpm_test_support.h"
#include "cores/qx10/keyboard.h"

#include <algorithm>
#include <cstdint>

using namespace vitrine;
using namespace vitrine::cores::cpm_test;

namespace {

constexpr const char* kCore = "qx10";
const std::filesystem::path kDisks = kMedia / "mame-sl/qx10_flop/qx10_flop";
const std::filesystem::path kCpmDisk = kDisks / "cpm22/epsnqx10.td0";
const std::filesystem::path kLaterCpmDisk = kDisks / "cpm22_83/qx10_cpm.imd";
const std::filesystem::path kDiagnosticDisk = kDisks / "cpm22mf/q10diags.td0";
const std::filesystem::path kValdocsDisk = kDisks / "tmp2/epsnvldc.td0";

// The monochrome card's text, from the start of its memory: a character in the low byte of each word.
std::string screen(host::Session& session) {
  constexpr std::uint64_t kWords = 80 * 25 * 4;
  auto* video = domain(session, "Video RAM");
  std::string text;
  for (std::uint64_t place = 0; place < kWords; ++place) {
    const auto code = video->peek(place * 2) & 0x7F;
    text += code < 0x20 ? ' ' : static_cast<char>(code);
  }
  return text;
}

bool shows(host::Session& session, std::string_view text) { return screen(session).find(text) != std::string::npos; }

bool ready(const std::filesystem::path& disk) { return have_firmware(kCore) && std::filesystem::exists(disk); }

std::unique_ptr<host::Session> start(const std::filesystem::path& disk, Settings settings = {}) {
  auto session = boot(kCore, settings);
  insert(*session, 0, disk);
  return session;
}

// CP/M's prompt, with nothing after it: the list of the drives before it begins "A> Left Diskette Drive". CP/M has just
// reset the keyboard, which tests its lights and sends nothing for most of a second after the prompt.
bool prompts(host::Session& session) {
  const bool prompted = run_until(session, 90, [&] { return shows(session, "A>        "); });
  run(session, 300); // the later disk lists its drives first: "A> Left Diskette Drive"
  return prompted;
}

} // namespace

TEST_CASE("QX-10: the ROM sets up the screen of each video card (local)", "[qx10][local]") {
  if (!have_firmware(kCore)) {
    SKIP("the QX-10's ROMs are not in tests/data/local/firmware");
  }
  const auto rate = [](const char* card) {
    const auto session = boot(kCore, {{"video", card}});
    run(*session, 200);
    INFO(card);
    // it asks for a disk, but on the colour card, which has no characters: there the ROM leaves every message out
    if (std::string_view(card) == "mono") {
      CHECK(colours(*session) >= 2);
    } else {
      CHECK(colours(*session) == 1);
    }
    return session->core().refresh_rate().to_double();
  };
  // 872 dots by 421 lines, and 864 by 441, at 16.67 MHz.
  const auto monochrome = rate("mono");
  CHECK(monochrome > 45.40);
  CHECK(monochrome < 45.42);
  const auto colour = rate("colour");
  CHECK(colour > 43.74);
  CHECK(colour < 43.76);
}

TEST_CASE("QX-10: CP/M starts and answers a typed command (local)", "[qx10][disk][local]") {
  for (const auto& disk : {kCpmDisk, kLaterCpmDisk}) {
    if (!ready(disk)) {
      SKIP("the QX-10's ROMs or its system disks are not in tests/data/local");
    }
    INFO(disk.string());
    const auto session = start(disk);
    const bool started = prompts(*session);
    INFO(screen(*session));
    REQUIRE(started);
    type(*session, kCore, "DIR\n", 300);
    INFO(screen(*session));
    CHECK(shows(*session, "COM"));
  }
}

TEST_CASE("QX-10: CP/M draws its text on the colour card (local)", "[qx10][disk][local]") {
  if (!ready(kCpmDisk)) {
    SKIP("the QX-10's ROMs or its system disks are not in tests/data/local");
  }
  const auto session = start(kCpmDisk, {{"video", "colour"}});
  CHECK(run_until(*session, 60, [&] { return colours(*session) >= 2; }));
}

TEST_CASE("QX-10: Valdocs starts (local)", "[qx10][disk][local]") {
  if (!ready(kValdocsDisk)) {
    SKIP("the QX-10's ROMs or Valdocs are not in tests/data/local");
  }
  const auto session = start(kValdocsDisk);
  const bool started =
      run_until(*session, 120, [&] { return shows(*session, "Valdocs") || shows(*session, "VALDOCS"); });
  INFO(screen(*session));
  CHECK(started);
}

TEST_CASE("QX-10: the keyboard's keys send their characters (local)", "[qx10][local]") {
  if (!ready(kCpmDisk)) {
    SKIP("the QX-10's ROMs or its system disks are not in tests/data/local");
  }
  const auto session = start(kCpmDisk);
  REQUIRE(prompts(*session));
  const auto typed = [&](std::string_view text) {
    type(*session, kCore, text, 60);
    INFO(screen(*session));
    CHECK(shows(*session, text));
  };
  typed("abcdefghijklmnopqrstuvwxyz");
  type(*session, kCore, "\n", 120);
  typed("0123456789-=;',./");
  type(*session, kCore, "\n", 120);
  typed("!#$%&*()_+:\"?<>[]");
}

TEST_CASE("QX-10: every key is on the on-screen keyboard", "[qx10]") {
  std::set<std::string> shown;
  for (const auto& row : cores::qx10::keyboard_rows()) {
    for (const auto& key : row.keys) {
      shown.insert(key.control);
    }
  }
  for (const auto& row : cores::qx10::kMatrix) {
    for (const auto* name : row) {
      if (name != nullptr) {
        INFO(name);
        CHECK(shown.count(name) == 1);
      }
    }
  }
}

TEST_CASE("QX-10: a program put in drive B runs, and the disk keeps what is written (local)", "[qx10][disk][local]") {
  if (!ready(kCpmDisk)) {
    SKIP("the QX-10's ROMs or its system disks are not in tests/data/local");
  }
  // LD C,9; LD DE,0109; CALL 5; RET; "IT RUNS$"
  const std::vector<std::uint8_t> program{0x0E, 0x09, 0x11, 0x09, 0x01, 0xCD, 0x05, 0x00, 0xC9,
                                          'I',  'T',  ' ',  'R',  'U',  'N',  'S',  '$'};
  const auto session = start(kCpmDisk);
  session->insert_media(1, program, "HELLO.COM");
  REQUIRE(prompts(*session));
  type(*session, kCore, "B:HELLO\n", 400);
  INFO(screen(*session));
  CHECK(shows(*session, "IT RUNS"));

  type(*session, kCore, "SAVE 1 B:KEPT.COM\n", 400);
  const auto written = session->core().service<emu::MediaBay>()->written(1, 0);
  REQUIRE(written.has_value());
  const auto again = start(kCpmDisk);
  again->insert_media(1, written->image, "kept." + written->extension);
  REQUIRE(prompts(*again));
  type(*again, kCore, "DIR B:\n", 400);
  INFO(screen(*again));
  CHECK(shows(*again, "KEPT"));
}

// It formats each track, writes it, and checks its CRCs with the DMA controller's verify transfers.
TEST_CASE("QX-10: Epson's own floppy test finds no fault (local)", "[qx10][disk][local]") {
  if (!ready(kDiagnosticDisk)) {
    SKIP("Epson's diagnostic disk is not in tests/data/local");
  }
  const auto session = start(kDiagnosticDisk);
  type(*session, kCore, "~2050{Key 1}23456789RYN\n~200{Key 3}", 300); // the key test comes first, then the menu
  const std::vector<std::uint8_t> program(100, 0xC9);
  session->insert_media(0, program, "SCRATCH.COM"); // on a formatted disk
  type(*session, kCore, "~250\n~300 ~300\n", 1200);
  INFO(screen(*session));
  CHECK(shows(*session, "FLOPPY TEST"));
  CHECK_FALSE(shows(*session, "DIAGNOSTIC CODE"));
  CHECK(shows(*session, "Current Track    0   1   2   3 ")); // it lists each track as it comes to it
}

TEST_CASE("QX-10: a run is deterministic and a savestate halfway replays it (local)", "[qx10][local]") {
  if (!ready(kCpmDisk)) {
    SKIP("the QX-10's ROMs or its system disks are not in tests/data/local");
  }
  check_deterministic([] { return start(kCpmDisk); }, 800);
  check_deterministic([] { return start(kCpmDisk, {{"video", "colour"}}); }, 400);
}

TEST_CASE("QX-10: the battery keeps the memory (local)", "[qx10][local]") {
  if (!have_firmware(kCore)) {
    SKIP("the QX-10's ROMs are not in tests/data/local/firmware");
  }
  const auto session = boot(kCore);
  auto kept = session->save_ram();
  REQUIRE(kept.has_value());
  REQUIRE(kept->size() == 2048 + 50);
  (*kept)[5] = 0xA5;
  kept->back() = 0x5A;
  session->load_save_ram(*kept);
  CHECK(session->save_ram() == kept);
  CHECK(domain(*session, "CMOS RAM")->peek(5) == 0xA5);
}

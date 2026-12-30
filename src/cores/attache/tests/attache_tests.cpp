// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Otrona Attache: the ROM's own tests pass (local firmware), CP/M starts from its disk, takes every key, prints,
// draws and plays, a disk keeps what was written on it, and a run is deterministic (local media).

#include "cores/cpm/tests/cpm_test_support.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using namespace vitrine::cores::cpm_test;

namespace {

constexpr const char* kCore = "attache";
const std::filesystem::path kSystemDisk = kMedia / "mame-sl/attache/attache_boot_2.2.5.imd";

bool ready() { return have_firmware(kCore) && std::filesystem::exists(kSystemDisk); }

// Every row of the display's memory: the top of the picture moves through it.
std::string screen(host::Session& session) {
  auto* memory = domain(session, "Characters");
  std::string text;
  for (std::uint64_t row = 0; row < 24; ++row) {
    for (std::uint64_t column = 0; column < 80; ++column) {
      const auto code = memory->peek(row * 128 + column);
      text += code < 0x20 || code > 0x7E ? '.' : static_cast<char>(code);
    }
    text += '\n';
  }
  return text;
}
bool shows(host::Session& session, std::string_view text) { return screen(session).find(text) != std::string::npos; }

// A machine that has started CP/M.
std::unique_ptr<host::Session> start() {
  auto session = boot(kCore, {});
  insert(*session, 0, kSystemDisk);
  REQUIRE(run_until(*session, 15, [&] { return shows(*session, "A>"); }));
  run(*session, 30);
  return session;
}

} // namespace

TEST_CASE("Attache: the ROM's own tests pass (local)", "[attache][local]") {
  if (!have_firmware(kCore)) {
    SKIP("the Attache's ROMs are not in tests/data/local");
  }
  const auto session = boot(kCore, {});
  REQUIRE(run_until(*session, 10, [&] { return shows(*session, "NOW IN TERMINAL MODE"); }));
  type(*session, kCore, "{Ctrl+Line Feed}~30", 30);
  // the display's memories, the battery's, the clock and the memory map: a failure prints a question mark or a number
  for (const char* test : {"H", "Q", "T", "M"}) {
    type(*session, kCore, test, 400);
    INFO(screen(*session));
    CHECK(shows(*session, "@" + std::string(test) + "   "));
  }
}

TEST_CASE("Attache: a run is deterministic and a savestate halfway replays it (local)", "[attache][local]") {
  if (!ready()) {
    SKIP("the Attache's ROMs or its disk are not in tests/data/local");
  }
  check_deterministic(
      [] {
        auto session = boot(kCore, {});
        insert(*session, 0, kSystemDisk);
        return session;
      },
      600);
}

TEST_CASE("Attache: CP/M starts, and the keys' characters reach the screen (local)", "[attache][disk][local]") {
  if (!ready()) {
    SKIP("the Attache's ROMs or its disk are not in tests/data/local");
  }
  const auto session = start();
  for (const char* line : {"abcdefghijklmnopqrstuvwxyz", "0123456789", "-=[];',./\\`", "!@#$%&*()^_+:\"<>|?"}) {
    type(*session, kCore, line, 30);
    INFO(screen(*session));
    CHECK(shows(*session, line));
    type(*session, kCore, "\n", 200);
  }
}

TEST_CASE("Attache: a key that is held repeats after half a second (local)", "[attache][disk][local]") {
  if (!ready()) {
    SKIP("the Attache's ROMs or its disk are not in tests/data/local");
  }
  const auto session = start();
  const auto hold = [&](std::initializer_list<const char*> keys, int frames) {
    for (int frame = 0; frame < frames; ++frame) {
      auto input = session->make_input();
      for (const char* key : keys) {
        input.set_pressed(*session->core().controller().find_button(key), true);
      }
      session->run_frame(input);
    }
    run(*session, 20);
  };
  hold({"Key X"}, 28);
  CHECK(shows(*session, "A>x "));
  hold({"Key X"}, 60); // once at first, and at 31, 39, 47 and 54 frames
  INFO(screen(*session));
  CHECK(shows(*session, "A>xxxxxx "));
  hold({"Key X", "Key B"}, 20); // only the first that the scan finds
  CHECK(shows(*session, "A>xxxxxxb "));
}

TEST_CASE("Attache: what CP/M prints goes to the printer (local)", "[attache][local]") {
  if (!ready()) {
    SKIP("the Attache's ROMs or its disk are not in tests/data/local");
  }
  const auto session = start();
  host::Typist typist(session->core(), kCore);
  typist.type("{Ctrl+P}DIR\n~400");
  std::string printed;
  for (int frame = 0; frame < 3000 && typist.busy(); ++frame) {
    auto input = session->make_input();
    typist.fill(input);
    session->run_frame(input);
    const auto bytes = session->core().service<emu::Printer>()->printed();
    printed.append(bytes.begin(), bytes.end());
  }
  INFO(printed);
  CHECK(printed.find("CHARTON  COM") != std::string::npos);
}

TEST_CASE("Attache: the clock runs and MUSIC plays (local)", "[attache][local]") {
  if (!ready()) {
    SKIP("the Attache's ROMs or its disk are not in tests/data/local");
  }
  const auto session = start();
  host::Typist typist(session->core(), kCore);
  typist.type("MUSIC\n");
  int loudest = 0;
  for (int frame = 0; frame < 900; ++frame) {
    auto input = session->make_input();
    typist.fill(input);
    session->run_frame(input);
    for (const auto sample : session->core().audio().samples) {
      loudest = std::max(loudest, std::abs(static_cast<int>(sample)));
    }
  }
  CHECK(loudest > 2000);

  const auto again = start();
  type(*again, kCore, "TIME\n", 400);
  INFO(screen(*again));
  CHECK(shows(*again, "DAY OF WEEK"));
  CHECK(shows(*again, "84  01  01"));
}

TEST_CASE("Attache: a file saved on a disk of ours is still there (local)", "[attache][disk][local]") {
  if (!ready()) {
    SKIP("the Attache's ROMs or its disk are not in tests/data/local");
  }
  const auto session = start();
  session->insert_media(1, std::vector<std::uint8_t>{0xC9}, "HELLO.COM");
  type(*session, kCore, "B:\n~150REN KEPT.COM=HELLO.COM\n", 500);
  INFO(screen(*session));
  const auto written = session->core().service<emu::MediaBay>()->written(1, 0);
  REQUIRE(written.has_value());
  REQUIRE_FALSE(written->image.empty());

  const auto again = start();
  again->insert_media(1, written->image, "saved." + written->extension);
  type(*again, kCore, "DIR B:\n", 400);
  INFO(screen(*again));
  CHECK(shows(*again, "KEPT "));
}

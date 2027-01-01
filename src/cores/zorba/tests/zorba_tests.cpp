// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Zorba: the ROM starts (local firmware), CP/M starts from its disk, takes every key and prints, a disk keeps what
// was written on it, and a run is deterministic (local media).

#include "cores/cpm/tests/cpm_test_support.h"

#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using namespace vitrine::cores::cpm_test;

namespace {

constexpr const char* kCore = "zorba";
const std::filesystem::path kDisks = kMedia / "mame-sl/zorba/zorba";
const std::filesystem::path kSystemDisk = kDisks / "cpm/zorba1.imd";
const std::filesystem::path kGames = kDisks / "zeus12/zeuslib. 012 public domain software.td0";

bool have_rom() { return std::filesystem::exists(kLocal / "firmware/zorba/780000.u47"); }
bool ready() { return have_rom() && std::filesystem::exists(kSystemDisk) && std::filesystem::exists(kGames); }

// The 25 rows of 80 columns that the DMA controller fetches; the BIOS keeps them where the ROM did.
std::string screen(host::Session& session) {
  constexpr std::uint64_t kScreen = 0xF700;
  auto* ram = domain(session, "RAM");
  std::string text;
  for (std::uint64_t row = 0; row < 25; ++row) {
    for (std::uint64_t column = 0; column < 80; ++column) {
      const auto code = ram->peek(kScreen + row * 80 + column);
      text += code < 0x20 || code > 0x7E ? '.' : static_cast<char>(code);
    }
    text += '\n';
  }
  return text;
}

bool shows(host::Session& session, std::string_view text) { return screen(session).find(text) != std::string::npos; }

// A machine with CP/M's disk in drive A that has been started.
std::unique_ptr<host::Session> start(Settings sync = {}) {
  auto session = boot(kCore, sync);
  insert(*session, 0, kSystemDisk);
  REQUIRE(run_until(*session, 10, [&] { return shows(*session, "hit Return"); }));
  type(*session, kCore, "~30\n", 30);
  return session;
}

bool prompts(host::Session& session) {
  return run_until(session, 60, [&] { return shows(session, "A>"); });
}

} // namespace

TEST_CASE("Zorba: the ROM asks for a disk (local)", "[zorba][local]") {
  if (!have_rom()) {
    SKIP("the Zorba's ROM is not in tests/data/local");
  }
  const auto session = boot(kCore, {});
  CHECK(run_until(*session, 10, [&] { return shows(*session, "and hit Return:"); }));
  CHECK(shows(*session, "MODULAR MICROS, INC."));
  CHECK(session->core().refresh_rate().to_double() == Catch::Approx(54.78).margin(0.01));
}

TEST_CASE("Zorba: a run is deterministic and a savestate halfway replays it (local)", "[zorba][local]") {
  if (!ready()) {
    SKIP("the Zorba's ROM or its disks are not in tests/data/local");
  }
  check_deterministic([] { return start(); }, 600);
}

TEST_CASE("Zorba: CP/M starts, and the keys' characters reach the screen (local)", "[zorba][disk][local]") {
  if (!ready()) {
    SKIP("the Zorba's ROM or its disks are not in tests/data/local");
  }
  const auto session = start();
  REQUIRE(prompts(*session));
  type(*session, kCore, "DIR\n", 200);
  INFO(screen(*session));
  CHECK(shows(*session, "TRACKRD"));
  for (const char* line : {"abcdefghijklmnopqrstuvwxyz", "0123456789", "-=[];',./\\", "!@#$%&\"*():+_><|"}) {
    type(*session, kCore, line, 30);
    INFO(screen(*session));
    CHECK(shows(*session, line));
    type(*session, kCore, "\n", 120);
  }
}

TEST_CASE("Zorba: a program runs from drive B (local)", "[zorba][disk][local]") {
  if (!ready()) {
    SKIP("the Zorba's ROM or its disks are not in tests/data/local");
  }
  const auto session = start();
  insert(*session, 1, kGames);
  REQUIRE(prompts(*session));
  type(*session, kCore, "B:BULLCOW\n", 60);
  const bool started = run_until(*session, 30, [&] { return shows(*session, "Bulls and Cows"); });
  INFO(screen(*session));
  CHECK(started);
}

TEST_CASE("Zorba: what CP/M prints goes to the serial printer, and to the parallel one after SETUP (local)", "[zorba][local]") {
  if (!ready()) {
    SKIP("the Zorba's ROM or its disks are not in tests/data/local");
  }
  const char* port = GENERATE("serial", "modem", "parallel");
  CAPTURE(port);
  const auto session = start({{"printer", std::string_view(port) == "modem" ? "serial" : port}});
  REQUIRE(prompts(*session));
  host::Typist typist(session->core(), kCore);
  if (std::string_view(port) == "modem") { // what goes out on the modem's port is printed too
    typist.type("STAT LST:=UL1:\n~200");
  } else if (std::string_view(port) == "parallel") {
    typist.type("SETUP\n~700B~150P~150C~200X~500"); // port B's protocol is "Centronics parallel"
  }
  typist.type("{Ctrl+P}DIR A*.*\n~200");
  std::string printed;
  for (int frame = 0; frame < 4000 && typist.busy(); ++frame) {
    auto input = session->make_input();
    typist.fill(input);
    session->run_frame(input);
    const auto bytes = session->core().service<emu::Printer>()->printed();
    printed.append(bytes.begin(), bytes.end());
  }
  INFO(printed);
  CHECK(printed.find("A: ASM      COM") != std::string::npos);
}

TEST_CASE("Zorba: PIP takes a file from a computer on the serial port (local)", "[zorba][serial][local]") {
  if (!ready()) {
    SKIP("the Zorba's ROM or its disks are not in tests/data/local");
  }
  const auto session = start();
  REQUIRE(prompts(*session));
  const auto slots = session->core().service<emu::MediaBay>()->slots();
  const auto slot = static_cast<std::size_t>(std::ranges::find(slots, "serial", &emu::MediaSlot::id) - slots.begin());
  REQUIRE(slot < slots.size());
  std::string text;
  for (int line = 1; line <= 20; ++line) {
    text += "LINE " + std::to_string(line) + " CAME BY CABLE\n";
  }
  session->insert_media(slot, std::vector<std::uint8_t>(text.begin(), text.end()), "cable.txt");
  type(*session, kCore, "PIP CABLE.TXT=TTY:\n", 1500); // onto the screen it would come twice: PIP echoes it
  type(*session, kCore, "TYPE CABLE.TXT\n", 600);
  INFO(screen(*session));
  CHECK(shows(*session, "LINE 19 CAME BY CABLE"));
  CHECK(shows(*session, "LINE 20 CAME BY CABLE"));
}

TEST_CASE("Zorba: a file saved on a disk of ours is still there (local)", "[zorba][disk][local]") {
  if (!ready()) {
    SKIP("the Zorba's ROM or its disks are not in tests/data/local");
  }
  const auto session = start();
  REQUIRE(prompts(*session));
  session->insert_media(1, std::vector<std::uint8_t>{0xC9}, "HELLO.COM");
  type(*session, kCore, "B:\n~120REN KEPT.COM=HELLO.COM\n", 400);
  INFO(screen(*session));
  const auto written = session->core().service<emu::MediaBay>()->written(1, 0);
  REQUIRE(written.has_value());
  REQUIRE_FALSE(written->image.empty());

  const auto again = start();
  again->insert_media(1, written->image, "saved." + written->extension);
  REQUIRE(prompts(*again));
  type(*again, kCore, "DIR B:\n", 300);
  INFO(screen(*again));
  CHECK(shows(*again, "KEPT "));
}

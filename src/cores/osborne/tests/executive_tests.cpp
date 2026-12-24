// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Osborne Executive: the ROM starts (local firmware), CP/M Plus and the p-System start from their disks and answer
// typed commands, a disk keeps what was written on it, and a run is deterministic (local media).

#include "cores/cpm/tests/cpm_test_support.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using namespace vitrine::cores::cpm_test;

namespace {

constexpr const char* kCore = "osborne";
const std::filesystem::path kDisks = kMedia / "mame-sl/osborne2/osborne2";
const std::filesystem::path kSystemDisk = kDisks / "system/cpmplus1.imd";
const std::filesystem::path kUtilities = kDisks / "system/cpmplus2.imd";
const std::filesystem::path kPSystem = kDisks / "psystem/ose-psys.td0";

bool have_rom() { return std::filesystem::exists(kLocal / "firmware/osborne/execv12.ud18"); }
bool ready() { return have_rom() && std::filesystem::exists(kSystemDisk); }

std::unique_ptr<host::Session> boot_executive() { return boot(kCore, {{"model", "executive"}}); }

// The 24 rows of 80 columns.
std::string screen(host::Session& session) {
  auto* video = domain(session, "Video");
  std::string text;
  for (std::uint64_t row = 0; row < 24; ++row) {
    for (std::uint64_t column = 0; column < 80; ++column) {
      const auto code = video->peek(row * 128 + column) & 0x7F;
      text += code < 0x20 ? '.' : static_cast<char>(code);
    }
    text += '\n';
  }
  return text;
}

bool shows(host::Session& session, std::string_view text) { return screen(session).find(text) != std::string::npos; }

// Whether the ROM asks for a disk, which it does after its self-test.
bool asks_for_disk(host::Session& session) {
  return run_until(session, 15, [&] { return shows(session, "INSERT DISK IN DRIVE A AND PRESS RETURN"); });
}

// A machine with a disk in drive A that has been started.
std::unique_ptr<host::Session> start(const std::filesystem::path& disk) {
  auto session = boot_executive();
  insert(*session, 0, disk);
  REQUIRE(asks_for_disk(*session));
  type(*session, kCore, "\n", 60);
  return session;
}

bool prompts(host::Session& session) {
  return run_until(session, 90, [&] { return shows(session, "A>"); });
}

} // namespace

TEST_CASE("Osborne Executive: the ROM starts and asks for a disk (local)", "[osborne][local]") {
  if (!have_rom()) {
    SKIP("the Executive's ROM is not in tests/data/local/firmware");
  }
  const auto session = boot_executive();
  const bool asked = asks_for_disk(*session);
  INFO(screen(*session));
  CHECK(asked);
  CHECK(shows(*session, "EXECUTIVE"));
  CHECK(colours(*session) >= 2);
  CHECK(session->core().refresh_rate().to_double() == 60.0);
}

TEST_CASE("Osborne Executive: a run is deterministic and a savestate halfway replays it (local)", "[osborne][local]") {
  if (!ready()) {
    SKIP("the Executive's ROM or its system disk are not in tests/data/local");
  }
  check_deterministic([] { return start(kSystemDisk); }, 600);
}

TEST_CASE("Osborne Executive: CP/M Plus starts and answers typed commands (local)", "[osborne][disk][local]") {
  if (!ready()) {
    SKIP("the Executive's ROM or its system disk are not in tests/data/local");
  }
  const auto session = start(kSystemDisk);
  const bool prompted = prompts(*session);
  INFO(screen(*session));
  REQUIRE(prompted);
  type(*session, kCore, "DIR\n", 600);
  CHECK(shows(*session, "CHARGEN"));
  type(*session, kCore, "SHOW\n", 900); // a program from the disk
  INFO(screen(*session));
  CHECK(shows(*session, "Space"));
}

TEST_CASE("Osborne Executive: the letters, digits and signs reach the screen (local)", "[osborne][disk][local]") {
  if (!ready()) {
    SKIP("the Executive's ROM or its system disk are not in tests/data/local");
  }
  const auto session = start(kSystemDisk);
  REQUIRE(prompts(*session));
  for (const char* line : {"abcdefghijklmnopqrstuvwxyz", "0123456789", "-=[];',./\\", "!@#$%^&\"*():+?_><"}) {
    type(*session, kCore, line, 30);
    INFO(screen(*session));
    CHECK(shows(*session, line));
    type(*session, kCore, "\n", 120);
  }
}

TEST_CASE("Osborne Executive: a file renamed on a disk stays renamed (local)", "[osborne][disk][local]") {
  if (!ready() || !std::filesystem::exists(kUtilities)) {
    SKIP("the Executive's ROM or its utilities disk are not in tests/data/local");
  }
  const auto session = start(kUtilities);
  REQUIRE(prompts(*session));
  // the files of the system's own disks are read only, so it is one on a disk of Vitrine's
  session->insert_media(1, std::vector<std::uint8_t>{0xC9}, "HELLO.COM");
  type(*session, kCore, "RENAME B:KEPT.COM=B:HELLO.COM\n", 900);
  INFO(screen(*session));
  const auto written = session->core().service<emu::MediaBay>()->written(1, 0);
  REQUIRE(written.has_value());
  INFO(written->note);
  REQUIRE_FALSE(written->image.empty());

  const auto again = start(kUtilities);
  again->insert_media(1, written->image, "saved." + written->extension);
  REQUIRE(prompts(*again));
  type(*again, kCore, "DIR B:\n", 600);
  INFO(screen(*again));
  CHECK(shows(*again, "KEPT "));
}

TEST_CASE("Osborne Executive: the UCSD p-System starts (local)", "[osborne][disk][local]") {
  if (!have_rom() || !std::filesystem::exists(kPSystem)) {
    SKIP("the Executive's ROM or its p-System disk are not in tests/data/local");
  }
  const auto session = start(kPSystem);
  const bool started = run_until(*session, 90, [&] { return shows(*session, "Command"); });
  INFO(screen(*session));
  CHECK(started);
}

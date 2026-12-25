// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Osborne Vixen: the ROM starts (local firmware), CP/M starts from its disks and answers typed commands, a disk
// keeps what was written on it, and a run is deterministic (local media).

#include "cores/cpm/tests/cpm_test_support.h"

#include <catch2/catch_approx.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using namespace vitrine::cores::cpm_test;

namespace {

constexpr const char* kCore = "osborne";
const std::filesystem::path kDisks = kMedia / "mame-sl/vixen/vixen";
const std::filesystem::path kSystemDisk = kDisks / "cpm/cpm_system.imd";
const std::filesystem::path kMenuDisk = kDisks / "system12/disk1.imd";

bool have_rom() {
  return std::filesystem::exists(kLocal / "firmware/osborne/osborne 4 mon rom v1.04 3p40082-03 a0a9.4c");
}
bool ready() { return have_rom() && std::filesystem::exists(kSystemDisk) && std::filesystem::exists(kMenuDisk); }

// The 26 rows of 80 columns.
std::string screen(host::Session& session) {
  auto* ram = domain(session, "RAM");
  std::string text;
  for (std::uint64_t row = 0; row < 26; ++row) {
    for (std::uint64_t column = 0; column < 80; ++column) {
      const auto code = ram->peek(0xF000 + row * 128 + column) & 0x7F;
      text += code < 0x20 ? '.' : static_cast<char>(code);
    }
    text += '\n';
  }
  return text;
}

bool shows(host::Session& session, std::string_view text) { return screen(session).find(text) != std::string::npos; }

// A machine with a disk in drive A that has been started.
std::unique_ptr<host::Session> start(const std::filesystem::path& disk) {
  auto session = boot(kCore, {{"model", "vixen"}});
  insert(*session, 0, disk);
  REQUIRE(run_until(*session, 10, [&] { return shows(*session, "PRESS RETURN"); }));
  type(*session, kCore, "\n", 30);
  return session;
}

bool prompts(host::Session& session) {
  return run_until(session, 60, [&] { return shows(session, "A>"); });
}

} // namespace

TEST_CASE("Osborne Vixen: a run is deterministic and a savestate halfway replays it (local)", "[osborne][local]") {
  if (!ready()) {
    SKIP("the Vixen's ROM or its disks are not in tests/data/local");
  }
  check_deterministic([] { return start(kMenuDisk); }, 600);
}

TEST_CASE("Osborne Vixen: CP/M starts, and the keys' characters reach the screen (local)", "[osborne][disk][local]") {
  if (!ready()) {
    SKIP("the Vixen's ROM or its disks are not in tests/data/local");
  }
  const auto session = start(kSystemDisk);
  REQUIRE(prompts(*session));
  CHECK(session->core().refresh_rate().to_double() == Catch::Approx(57.78).margin(0.01));
  type(*session, kCore, "DIR\n", 200);
  INFO(screen(*session));
  CHECK(shows(*session, "SYSGEN"));
  for (const char* line : {"abcdefghijklmnopqrstuvwxyz", "0123456789", "-=[];',./\\", "!@#$%^&\"*():+?_><"}) {
    type(*session, kCore, line, 30);
    INFO(screen(*session));
    CHECK(shows(*session, line));
    type(*session, kCore, "\n", 120);
  }
  type(*session, kCore, "A{Left Brace}{Shift+Left Brace}", 30); // keys that the Osborne 1 lacks
  CHECK(shows(*session, "a{}"));
}

TEST_CASE("Osborne Vixen: SuperCalc runs from the system disk's menu (local)", "[osborne][disk][local]") {
  if (!ready()) {
    SKIP("the Vixen's ROM or its disks are not in tests/data/local");
  }
  const auto session = start(kMenuDisk);
  REQUIRE(run_until(*session, 60, [&] { return shows(*session, "COM MENU"); }));
  type(*session, kCore, "5", 60);
  const bool started = run_until(*session, 60, [&] { return shows(*session, "SuperCalc2"); });
  INFO(screen(*session));
  CHECK(started);
}

TEST_CASE("Osborne Vixen: a file saved on a disk of ours is still there (local)", "[osborne][disk][local]") {
  if (!ready()) {
    SKIP("the Vixen's ROM or its disks are not in tests/data/local");
  }
  const auto session = start(kSystemDisk);
  REQUIRE(prompts(*session));
  session->insert_media(1, std::vector<std::uint8_t>{0xC9}, "HELLO.COM");
  type(*session, kCore, "B:\n~120REN KEPT.COM=HELLO.COM\n", 400);
  INFO(screen(*session));
  const auto written = session->core().service<emu::MediaBay>()->written(1, 0);
  REQUIRE(written.has_value());
  REQUIRE_FALSE(written->image.empty());

  const auto again = start(kSystemDisk);
  again->insert_media(1, written->image, "saved." + written->extension);
  REQUIRE(prompts(*again));
  type(*again, kCore, "DIR B:\n", 300);
  INFO(screen(*again));
  CHECK(shows(*again, "KEPT "));
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Bondwells: the ROMs start (local firmware), CP/M starts from their disks, takes every key and prints, a disk
// keeps what was written on it, and a run is deterministic (local media).

#include "cores/cpm/tests/cpm_test_support.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using namespace vitrine::cores::cpm_test;

namespace {

constexpr const char* kCore = "bondwell";
const std::filesystem::path kDisks = kMedia / "mame-sl/bondwell";
const std::filesystem::path kCpm12 = kDisks / "bw12/cpm22/bw12cpm2.imd";
const std::filesystem::path kCpm14 = kDisks / "bw14/cpm30/cpm3sys1.cqm";
const std::filesystem::path kCpm2 = kDisks / "bw2/cpm22/cpm22.imd";

bool ready() {
  return have_firmware(kCore, true) && std::filesystem::exists(kCpm12) && std::filesystem::exists(kCpm14) &&
         std::filesystem::exists(kCpm2);
}

// The 12's and 14's text, wherever the 6845's start address has it.
std::string screen(host::Session& session) {
  auto* memory = domain(session, "Screen");
  std::string text;
  for (std::uint64_t at = 0; at < memory->size(); ++at) {
    const auto code = memory->peek(at) & 0x7F;
    text += code < 0x20 || code > 0x7E ? '.' : static_cast<char>(code);
  }
  return text;
}
bool shows(host::Session& session, std::string_view text) { return screen(session).find(text) != std::string::npos; }

// A machine with its CP/M disk in drive A that has been asked to start.
std::unique_ptr<host::Session> start(const char* model, const std::filesystem::path& disk, int tests) {
  auto session = boot(kCore, {{"model", model}});
  insert(*session, 0, disk);
  run(*session, tests);
  type(*session, kCore, " ", 10);
  return session;
}
std::unique_ptr<host::Session> start_12() { return start("bw12", kCpm12, 450); }
std::unique_ptr<host::Session> start_2() { return start("bw2", kCpm2, 200); }

// The 12 as far as CP/M's prompt.
std::unique_ptr<host::Session> prompt_12() {
  auto session = start_12();
  REQUIRE(run_until(*session, 30, [&] { return shows(*session, "Select option"); }));
  type(*session, kCore, "~30E", 60);
  REQUIRE(run_until(*session, 10, [&] { return shows(*session, "A>"); }));
  return session;
}

std::string print(host::Session& session, std::string_view script) {
  host::Typist typist(session.core(), kCore);
  typist.type(script);
  std::string printed;
  for (int frame = 0; frame < 3000 && typist.busy(); ++frame) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
    const auto bytes = session.core().service<emu::Printer>()->printed();
    printed.append(bytes.begin(), bytes.end());
  }
  return printed;
}

std::ptrdiff_t dark_dots(host::Session& session) {
  const auto video = session.core().video();
  const auto pixels =
      std::span(video.pixels, static_cast<std::size_t>(video.width) * static_cast<std::size_t>(video.height));
  return std::ranges::count(pixels, 0xFF313910U);
}

} // namespace

TEST_CASE("Bondwell 12 and 14: the ROM's tests pass (local)", "[bondwell][local]") {
  if (!have_firmware(kCore)) {
    SKIP("the Bondwells' ROMs are not in tests/data/local");
  }
  for (const char* model : {"bw12", "bw14"}) {
    const auto session = boot(kCore, {{"model", model}});
    run(*session, 1500);
    INFO(model << ": " << screen(*session));
    CHECK(shows(*session, "PRESS ANY KEY"));
    CHECK_FALSE(shows(*session, "rror"));
  }
}

TEST_CASE("Bondwell: a run is deterministic and a savestate halfway replays it (local)", "[bondwell][local]") {
  if (!ready()) {
    SKIP("the Bondwells' ROMs or their disks are not in tests/data/local");
  }
  check_deterministic([] { return start_12(); }, 600);
  check_deterministic([] { return start_2(); }, 600);
}

TEST_CASE("Bondwell 12: CP/M starts, and the keys' characters reach the screen (local)", "[bondwell][disk][local]") {
  if (!ready()) {
    SKIP("the Bondwells' ROMs or their disks are not in tests/data/local");
  }
  const auto session = prompt_12();
  type(*session, kCore, "DIR\n", 200);
  INFO(screen(*session));
  CHECK(shows(*session, "MOVCPM"));
  for (const char* line : {"abcdefghijklmnopqrstuvwxyz", "0123456789", "-^[]@;:,./", "!\"#$%&'()=+*<>?"}) {
    type(*session, kCore, line, 30);
    INFO(screen(*session));
    CHECK(shows(*session, line));
    type(*session, kCore, "\n", 150);
  }
}

TEST_CASE("Bondwell 12: what CP/M prints goes to the printer (local)", "[bondwell][local]") {
  if (!ready()) {
    SKIP("the Bondwells' ROMs or their disks are not in tests/data/local");
  }
  const auto session = prompt_12();
  const auto printed = print(*session, "{Ctrl+P}DIR\n~400");
  INFO(printed);
  CHECK(printed.find("SPEECH   COM") != std::string::npos);
}

TEST_CASE("Bondwell 14: CP/M Plus starts from a CopyQM disk (local)", "[bondwell][disk][local]") {
  if (!ready()) {
    SKIP("the Bondwells' ROMs or their disks are not in tests/data/local");
  }
  const auto session = start("bw14", kCpm14, 1500);
  const bool menu = run_until(*session, 40, [&] { return shows(*session, "Select option"); });
  INFO(screen(*session));
  CHECK(menu);
}

TEST_CASE("Bondwell 12: a file saved on a disk of ours is still there (local)", "[bondwell][disk][local]") {
  if (!ready()) {
    SKIP("the Bondwells' ROMs or their disks are not in tests/data/local");
  }
  const auto session = prompt_12();
  session->insert_media(1, std::vector<std::uint8_t>{0xC9}, "HELLO.COM");
  type(*session, kCore, "B:\n~150REN KEPT.COM=HELLO.COM\n", 500);
  INFO(screen(*session));
  const auto written = session->core().service<emu::MediaBay>()->written(1, 0);
  REQUIRE(written.has_value());
  REQUIRE_FALSE(written->image.empty());

  const auto again = prompt_12();
  again->insert_media(1, written->image, "saved." + written->extension);
  type(*again, kCore, "DIR B:\n", 400);
  INFO(screen(*again));
  CHECK(shows(*again, "KEPT "));
}

TEST_CASE("Bondwell 2: CP/M starts, prints and shows its LCD (local)", "[bondwell][disk][local]") {
  if (!ready()) {
    SKIP("the Bondwells' ROMs or their disks are not in tests/data/local");
  }
  const auto session = start_2();
  CHECK(dark_dots(*session) > 1000);
  run(*session, 1700); // to the menu
  const auto printed = print(*session, "{Ctrl+C}~300{Ctrl+P}DIR\n~600");
  INFO(printed);
  CHECK(printed.find("AUTORUN  COM") != std::string::npos);
  CHECK(printed.starts_with("dir")); // and not what the ROM sends at the start
}

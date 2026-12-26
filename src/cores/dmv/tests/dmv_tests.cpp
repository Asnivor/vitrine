// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The NCR Decision Mate V, with local firmware and media: the ROM's own message, CP/M-80 from a disk to a prompt that
// answers what is typed, both video boards, the controls, and a run that is deterministic.

#include "cores/cpm/tests/cpm_test_support.h"
#include "cores/shared/tests/test_machine.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

using namespace vitrine;
using namespace vitrine::cores::cpm_test;

namespace {

constexpr const char* kCore = "dmv";
const std::filesystem::path kDisks = kLocal / "x86b/dmv/disks";
const std::filesystem::path kCpm = kDisks / "cpm80/cpm80a_580sys.td0";
const std::filesystem::path kGames = kDisks / "cpmgames/cpmgamesa_80sysgam.td0";
const std::filesystem::path kCpm86 = kDisks / "cpm86/cpm86b_586ori.td0";
const std::filesystem::path kDos = kDisks / "msdos211/msdos211m_dmv_ms-dos_2.11_sn07686.ima";
constexpr const char* kMissing = "the Decision Mate V's ROMs or its disks are not in tests/data/local";

bool ready(const std::filesystem::path& disk) { return have_firmware(kCore) && std::filesystem::exists(disk); }

// The characters in the display's memory, each the low byte of a word; what isn't a letter becomes a space.
std::string screen(host::Session& session) {
  constexpr std::uint64_t kWords = 0x4000;
  auto* memory = domain(session, "Video RAM");
  REQUIRE(memory != nullptr);
  std::string text;
  for (std::uint64_t word = 0; word < kWords; ++word) {
    const auto code = memory->peek(word * 2);
    text += code >= 0x20 && code < 0x7F ? static_cast<char>(code) : ' ';
  }
  return text;
}

std::unique_ptr<host::Session> start(const std::filesystem::path& disk, Settings settings = {}) {
  auto session = boot(kCore, settings);
  insert(*session, 0, disk);
  return session;
}

} // namespace

TEST_CASE("DMV: without a disk the ROM asks for one (local)", "[dmv][local]") {
  if (!have_firmware(kCore)) {
    SKIP(kMissing);
  }
  const auto session = boot(kCore);
  run(*session, 400);
  const auto text = screen(*session);
  INFO(text);
  CHECK(text.find("DISK") != std::string::npos);
  CHECK(session->core().video().width == 672);
}

TEST_CASE("DMV: the monochrome board's ROM starts too (local)", "[dmv][local]") {
  if (!have_firmware(kCore, true)) {
    SKIP(kMissing);
  }
  const auto session = boot(kCore, {{"video", "mono"}});
  run(*session, 400);
  const auto text = screen(*session);
  INFO(text);
  CHECK(text.find("DISK") != std::string::npos);
  CHECK(colours(*session) == 2);
}

TEST_CASE("DMV: CP/M-80 starts from its disk and answers DIR (local)", "[dmv][disk][local]") {
  if (!ready(kCpm)) {
    SKIP(kMissing);
  }
  const auto session = start(kCpm);
  REQUIRE(run_until(*session, 40, [&] { return screen(*session).find("A>") != std::string::npos; }));
  type(*session, kCore, "DIR\n", 200);
  const auto text = screen(*session);
  INFO(text);
  CHECK(text.find("COM") != std::string::npos);
}

TEST_CASE("DMV: every key makes its character at CP/M's prompt (local)", "[dmv][disk][local]") {
  if (!ready(kCpm)) {
    SKIP(kMissing);
  }
  const auto session = start(kCpm);
  REQUIRE(run_until(*session, 40, [&] { return screen(*session).find("A>") != std::string::npos; }));
  for (const std::string line : {"abcdefghijklmnopqrstuvwxyz", "0123456789", "-=/,.;'[]", "!@#$%&*()_+?:\"<>"}) {
    type(*session, kCore, line, 60);
    const auto text = screen(*session);
    INFO(text);
    // CP/M's prompt shows letters as capitals only once the line is entered: what is typed stays as typed
    CHECK((text.find(line) != std::string::npos));
    type(*session, kCore, "\n", 100);
  }
}

TEST_CASE("DMV: a disk of games starts (local)", "[dmv][disk][local]") {
  if (!ready(kGames)) {
    SKIP(kMissing);
  }
  const auto session = start(kGames);
  CHECK(run_until(*session, 40, [&] { return screen(*session).find("A>") != std::string::npos; }));
}

TEST_CASE("DMV: the 8088 module starts CP/M-86, which answers DIR (local)", "[dmv][disk][local]") {
  if (!have_firmware(kCore, true) || !std::filesystem::exists(kCpm86)) {
    SKIP(kMissing);
  }
  const auto session = start(kCpm86, {{"processor", "k230"}, {"memory", "512"}});
  REQUIRE(run_until(*session, 40, [&] { return screen(*session).find("A>") != std::string::npos; }));
  CHECK(screen(*session).find("CP/M-86") != std::string::npos);
  type(*session, kCore, "DIR\n", 300);
  const auto text = screen(*session);
  INFO(text);
  CHECK(text.find("CMD") != std::string::npos);
}

// NCR's master disk doesn't go to a prompt: it greets its owner and leads through a backup copy.
TEST_CASE("DMV: the 8088 module starts MS-DOS, whose first questions take the keys (local)", "[dmv][disk][local]") {
  if (!have_firmware(kCore, true) || !std::filesystem::exists(kDos)) {
    SKIP(kMissing);
  }
  const auto session = start(kDos, {{"processor", "k230"}, {"memory", "512"}});
  REQUIRE(
      run_until(*session, 90, [&] { return screen(*session).find("Press any key to begin") != std::string::npos; }));
  CHECK(screen(*session).find("selection of the NCR DECISION MATE V and the MS-DOS operating") != std::string::npos);
  type(*session, kCore, " ", 200);
  const auto text = screen(*session);
  INFO(text);
  CHECK(text.find("Do you have 1 or 2 flexible disk drives ?") != std::string::npos);
}

TEST_CASE("DMV: a run is deterministic and a savestate halfway replays it (local)", "[dmv][local]") {
  if (!ready(kCpm)) {
    SKIP(kMissing);
  }
  check_deterministic([] { return start(kCpm); }, 600);
}

TEST_CASE("DMV: the bindings and the on-screen keys are the controller's (local)", "[dmv][local]") {
  cores::testing::TestMachine machine(kCore, "dmv");
  cores::testing::check_controls(machine);
}

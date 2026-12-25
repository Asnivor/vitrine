// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Iskra Delta Partner, with local firmware and media: CP/M Plus from the hard disk to a prompt that takes every
// key, a printed line, a floppy that keeps what was written on it, the graphics, and a run that is deterministic.

#include "cores/cpm/tests/cpm_test_support.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

using namespace vitrine;
using namespace vitrine::cores::cpm_test;

namespace {

constexpr const char* kCore = "idpartner";
const std::filesystem::path kDisks = kMedia / "idpartner";
constexpr const char* kHardDisk = "TrdiDisk.img";
constexpr const char* kBlankFloppy = "Prazna.img";
constexpr const char* kMissing = "the Partner's ROMs or its disks are not in tests/data/local";

bool ready(const char* disk) { return have_firmware(kCore, true) && std::filesystem::exists(kDisks / disk); }

// What the machine prints while a script is typed.
std::string printed(host::Session& session, std::string_view script) {
  host::Typist typist(session.core(), kCore);
  typist.type(script);
  std::string text;
  for (int frame = 0; frame < 6000 && typist.busy(); ++frame) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
    const auto bytes = session.core().service<emu::Printer>()->printed();
    text.append(bytes.begin(), bytes.end());
  }
  return text;
}

// A machine at CP/M's prompt that prints all it shows from here on.
std::unique_ptr<host::Session> start() {
  auto session = boot(kCore, {});
  insert(*session, 1, kDisks / kHardDisk);
  run(*session, 1700);
  type(*session, kCore, " ~100{Ctrl+P}", 10);
  return session;
}

std::string memory_text(host::Session& session, const char* name, std::size_t bytes) {
  auto* memory = domain(session, name);
  std::string text;
  for (std::uint64_t at = 0; at < bytes; ++at) {
    text += static_cast<char>(memory->peek(at));
  }
  return text;
}

} // namespace

TEST_CASE("Partner: a run is deterministic and a savestate halfway replays it (local)", "[idpartner][local]") {
  if (!ready(kHardDisk)) {
    SKIP(kMissing);
  }
  check_deterministic(
      [] {
        auto session = boot(kCore, {});
        insert(*session, 1, kDisks / kHardDisk);
        return session;
      },
      1700);
}

TEST_CASE("Partner: CP/M Plus starts from the hard disk and prints (local)", "[idpartner][disk][local]") {
  if (!ready(kHardDisk)) {
    SKIP(kMissing);
  }
  const auto session = start();
  const auto text = printed(*session, "SHOW A:[DRIVE]\n~300");
  INFO(text);
  CHECK(text.find("Drive Characteristics") != std::string::npos);
  CHECK(text.find("256: Bytes / Physical Record") != std::string::npos);
}

TEST_CASE("Partner: every key makes its character (local)", "[idpartner][local]") {
  if (!ready(kHardDisk)) {
    SKIP(kMissing);
  }
  const auto session = start();
  for (const std::string line : {"abcdefghijklmnopqrstuvwxyz", "0123456789", "-=/,.<>;:!\"#$%'&*()_+?", "[]\\^@`|"}) {
    const auto shown = printed(*session, line + "~20\n~200");
    INFO(shown);
    CHECK(shown.find(line) != std::string::npos);
  }
}

TEST_CASE("Partner: a file copied to a floppy is still there on another machine (local)", "[idpartner][disk][local]") {
  if (!ready(kHardDisk) || !ready(kBlankFloppy)) {
    SKIP(kMissing);
  }
  const auto session = start();
  insert(*session, 0, kDisks / kBlankFloppy);
  const auto text = printed(*session, "PIP B:=A:PROFILE.SUB\n~600DIR B:\n~200");
  INFO(text);
  CHECK(text.find("B: PROFILE  SUB") != std::string::npos);
  const auto written = session->core().service<emu::MediaBay>()->written(0, 0);
  REQUIRE(written.has_value());
  REQUIRE_FALSE(written->image.empty());

  const auto again = start();
  again->insert_media(0, written->image, "saved." + written->extension);
  const auto listed = printed(*again, "DIR B:\n~200");
  INFO(listed);
  CHECK(listed.find("B: PROFILE  SUB") != std::string::npos);
}

TEST_CASE("Partner: the two-floppy model finds that a blank disk has no system (local)", "[idpartner][disk][local]") {
  if (!ready(kBlankFloppy)) {
    SKIP(kMissing);
  }
  const auto session = boot(kCore, {{"model", "2fg"}});
  const auto fresh = memory_text(*session, "Graphics RAM", 0x8000);
  insert(*session, 0, kDisks / kBlankFloppy);
  run(*session, 300);
  const auto testing = memory_text(*session, "Graphics RAM", 0x8000);
  run(*session, 300);
  const auto message = memory_text(*session, "Graphics RAM", 0x8000);
  CHECK(testing != fresh);
  CHECK(message != testing); // NO SYSTEM ON DISK, which it draws
}

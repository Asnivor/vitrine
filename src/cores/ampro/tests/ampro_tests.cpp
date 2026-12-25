// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Ampro Little Boards, with local firmware and media: a system disk to a prompt that takes every key, a printed
// directory, a floppy that keeps what was written on it, the SCSI hard disk, and a run that is deterministic.

#include "cores/cpm/tests/cpm_test_support.h"

#include <catch2/generators/catch_generators.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using namespace vitrine::cores::cpm_test;

namespace {

constexpr const char* kCore = "ampro";
const std::filesystem::path kDisks = kLocal / "cpm2/dunfield/amproz80";
constexpr const char* kSystem = "SYSTEM1.IMD";
constexpr const char* kScsiSystem = "SOURCE2.IMD";
constexpr const char* kTools = "HDTOOLS.IMD";
constexpr const char* kMissing = "the Ampro's ROMs or its disks are not in tests/data/local";
constexpr std::size_t kHardDiskSlot = 2;
constexpr int kStartFrames = 400;

bool ready(const char* disk) { return have_firmware(kCore, true) && std::filesystem::exists(kDisks / disk); }

std::unique_ptr<host::Session> start(const char* disk, Settings sync = {}) {
  auto session = boot(kCore, sync);
  insert(*session, 0, kDisks / disk);
  return session;
}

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

} // namespace

TEST_CASE("Ampro: a run is deterministic and a savestate halfway replays it (local)", "[ampro][local]") {
  if (!ready(kSystem)) {
    SKIP(kMissing);
  }
  check_deterministic([] { return start(kSystem); }, kStartFrames);
}

TEST_CASE("Ampro: both boards start the system disk and print its directory (local)", "[ampro][local]") {
  if (!ready(kSystem)) {
    SKIP(kMissing);
  }
  const std::string model = GENERATE("plus", "little");
  CAPTURE(model);
  auto session = start(kSystem, {{"model", model.c_str()}});
  run(*session, kStartFrames);
  const auto text = printed(*session, " ~20{Ctrl+P}SD{Return}~400");
  CHECK(text.find("STARTUP .COM") != std::string::npos);
}

TEST_CASE("Ampro: a floppy keeps what was written on it (local)", "[ampro][local]") {
  if (!ready(kSystem)) {
    SKIP(kMissing);
  }
  auto session = start(kSystem);
  insert(*session, 1, kDisks / kTools);
  run(*session, kStartFrames);
  type(*session, kCore, "PIP A:=B:SWAP.COM{Return}~600", 10);
  const auto written = session->core().service<emu::MediaBay>()->written(0, 0);
  REQUIRE(written.has_value());
  const std::string image(written->image.begin(), written->image.end());
  CHECK(image.find("SWAP    COM") != std::string::npos);
}

TEST_CASE("Ampro: a hard disk is partitioned and written (local)", "[ampro][local]") {
  if (!ready(kScsiSystem) || !ready(kTools)) {
    SKIP(kMissing);
  }
  auto session = start(kScsiSystem);
  insert(*session, 1, kDisks / kTools);
  constexpr std::size_t kImageSize = std::size_t{306} * 2 * 17 * 512;
  auto* bay = session->core().service<emu::MediaBay>();
  static_cast<void>(bay->add(kHardDiskSlot, std::vector<std::uint8_t>(kImageSize, 0xE5), "blank.hdd"));
  run(*session, kStartFrames);
  // HINIT: a partition F: of 4000K on unit 0 of address 0.
  type(*session, kCore, "B:HINIT{Return}~400Y~100D~200 0~200 1~200 0~250A~300F~250 4000{Return}~250{Esc}~300", 10);
  CHECK_FALSE(bay->written(kHardDiskSlot, 0).has_value());
  type(*session, kCore, "F:{Return}~100SAVE 1 HELLO.TXT{Return}~300", 10);
  const auto written = bay->written(kHardDiskSlot, 0);
  REQUIRE(written.has_value());
  const std::string image(written->image.begin(), written->image.end());
  CHECK(image.find("HELLO   TXT") != std::string::npos);
}

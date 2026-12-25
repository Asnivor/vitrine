// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Amstrad PcW16 with its local system and disks: the start, the system set up from the rescue disk, a savestate in
// the middle of that, and the flash memory kept. Its hardware is tested by tests/roms/pcw16, which needs neither.

#include "cores/cpm/tests/cpm_test_support.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

using namespace vitrine;
using namespace vitrine::cores::cpm_test;

namespace {

constexpr const char* kCore = "pcw16";
const std::filesystem::path kRescue = kLocal / "pcw16" / "os rescue disk 1.12.dsk";
constexpr const char* kMissing = "the PcW16's system or its rescue disk is not in tests/data/local";
constexpr int kDesktopFrames = 1300; // to the first dialogue, after the memory test

bool ready() { return have_firmware(kCore, true) && std::filesystem::exists(kRescue); }

std::unique_ptr<host::Session> start(bool rescue) {
  auto session = boot(kCore);
  if (rescue) {
    insert(*session, 0, kRescue);
  }
  return session;
}

} // namespace

TEST_CASE("PcW16: a savestate while the system is copied from the disk replays it (local)", "[pcw16][local]") {
  if (!ready()) {
    SKIP(kMissing);
  }
  check_deterministic([] { return start(true); }, kDesktopFrames);
}

TEST_CASE("PcW16: its system asks for the rescue disk and copies from it (local)", "[pcw16][local]") {
  if (!ready()) {
    SKIP(kMissing);
  }
  auto with = start(true);
  auto without = start(false);
  const auto as_sold = with->core().service<emu::SaveRam>()->save_ram();
  run(*with, kDesktopFrames);
  run(*without, kDesktopFrames);
  CHECK(with->core().service<emu::SaveRam>()->save_ram() != as_sold);
  CHECK(without->core().service<emu::SaveRam>()->save_ram() == as_sold);
}

TEST_CASE("PcW16: the flash memory is kept", "[pcw16][local]") {
  if (!have_firmware(kCore, true)) {
    SKIP(kMissing);
  }
  constexpr std::size_t kDocuments = 0x90000;
  auto first = boot(kCore);
  auto* memory = first->core().service<emu::SaveRam>();
  auto flash = memory->save_ram();
  REQUIRE(flash.size() == 0x100000);
  std::ranges::fill(std::span(flash).subspan(kDocuments, 256), std::uint8_t{0x5A});
  memory->load_save_ram(flash);
  CHECK(memory->save_ram() == flash);
  // Memory of another size isn't this machine's: it is as it was sold.
  memory->load_save_ram(std::span(flash).first(1000));
  CHECK(memory->save_ram()[kDocuments] != 0x5A);
}

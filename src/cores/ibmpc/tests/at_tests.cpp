// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/tests/machine_bench.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <filesystem>
#include <string>
#include <string_view>
#include <tuple>

namespace vitrine::cores {

using namespace ibmpc_tests;

namespace {

const std::filesystem::path kHardDisk = kLocal / "ibmpc/chd/ibm5170_hdd/msdos622/msdos622.chd";

bool has_at_firmware() {
  const auto firmware = options().firmware;
  return firmware("ibmpc.5170-bios-1985-even") && firmware("ibmpc.5170-bios-1984-even") &&
         firmware("ibmpc.at286-bios") && firmware("ibmpc.at386-bios") && firmware("ibmpc.at486-bios") &&
         firmware("ibmpc.ega-bios") && firmware("ibmpc.vga-bios") && firmware("ibmpc.et4000-bios");
}

void insert_hard_disk(host::Session& session, std::size_t slot) {
  for (auto& file : host::read_media_files(kHardDisk, *session.core().service<emu::MediaBay>(), slot)) {
    session.insert_media(slot, std::move(file));
  }
}

} // namespace

TEST_CASE("The AT's BIOSes start BASIC on every display (local)", "[ibmpc][at]") {
  if (!has_at_firmware()) {
    SKIP("Local AT ROMs unavailable");
  }
  for (const auto& [bios, display] :
       {std::pair{"1984", "cga"}, std::pair{"1985", "ega"}, std::pair{"1985", "vga"}, std::pair{"1985", "hercules"},
        std::pair{"1984", "mda"}, std::pair{"1985-11", "ega"}}) {
    CAPTURE(bios, display);
    if (std::string_view(bios) == "1985-11" && !options().firmware("ibmpc.5170-bios-1985-11-even")) {
      continue;
    }
    auto session = make({{"model", "5170"}, {"bios_5170", bios}, {"video_5170", display}, {"ram_5170", "512"}});
    const int columns = std::string_view(display) == "mda" || std::string_view(display) == "hercules" ? 80 : 40;
    REQUIRE(run_until(*session, "Ok", 4000, columns));
    type(*session, "PRINT 6*7\n");
    const bool answered = run_until(*session, " 42", 100, columns);
    INFO(screen(*session, columns));
    CHECK(answered);
  }
}

TEST_CASE("The AT reads a diskette of 360 KB in its 1.2 MB drive, and sees it changed (local)", "[ibmpc][at]") {
  auto session = has_at_firmware() ? make({{"model", "5170"}}) : nullptr;
  if (session == nullptr || !insert(*session, 0, "ibm5150/pcdos21.zip", "")) {
    SKIP("Local AT ROMs or diskettes unavailable");
  }
  REQUIRE(run_until(*session, "Enter new date", 4000));
  type(*session, "\n\n");
  REQUIRE(run_until(*session, "A>", 300));
  type(*session, "DIR C*.*\n");
  CHECK(run_until(*session, "CHKDSK   COM", 600));
  REQUIRE(insert(*session, 0, "ibm5150/alleycat.zip", ""));
  run(*session, 120);
  type(*session, "CLS\nDIR\n");
  const bool changed = run_until(*session, "File", 900) && screen(*session, 80).find("CHKDSK") == std::string::npos;
  INFO(screen(*session, 80));
  CHECK(changed);
}

TEST_CASE("The clones start DOS from an IDE disk and answer a typed line (local)", "[ibmpc][at]") {
  if (!has_at_firmware() || !std::filesystem::exists(kHardDisk)) {
    SKIP("Local AT ROMs or hard disk unavailable");
  }
  for (const auto& [model, display, card] : {std::tuple{"at286", "ega", "sb-2.0"}, std::tuple{"at386", "vga", "sb-pro"},
                                             std::tuple{"at486", "et4000", "sb-16"}}) {
    CAPTURE(model, display);
    auto session = make({{"model", model}, {"video_at", display}, {"sound_at", card}, {"coprocessor_at", "fitted"}});
    insert_hard_disk(*session, 1);
    CHECK(run_until(*session, "Numeric Processor  : Present", 3000));
    REQUIRE(run_until(*session, "SMARTDRV", 4000));
    CHECK(screen(*session, 80).find("Unable to control A20") == std::string::npos);
    run(*session, 200);
    type(*session, "VER\n");
    const bool answered = run_until(*session, "MS-DOS Version 6.22", 300);
    INFO(screen(*session, 80));
    CHECK(answered);
    // The Sound Blaster says AAh once it is reset, and the CD-ROM drive has its signature.
    type(*session, "CLS\nDEBUG\nO 226 1\nO 226 0\nI 22A\nI 174\n");
    const bool found = run_until(*session, "-i 174\n14", 300);
    INFO(screen(*session, 80));
    CHECK(found);
    CHECK(screen(*session, 80).find("-i 22a\nAA") != std::string::npos);
  }
}

TEST_CASE("The clones start with 16 MB, the last of it under the BIOS (local)", "[ibmpc][at]") {
  auto session = has_at_firmware() ? make({{"model", "at486"}, {"ram_486", "16384"}, {"drive_a_386", "360"}}) : nullptr;
  if (session == nullptr || !insert(*session, 0, "ibm5150/pcdos21.zip", "")) {
    SKIP("Local AT ROMs or diskettes unavailable");
  }
  const bool started = run_until(*session, "Enter new date", 4000);
  INFO(screen(*session, 80));
  CHECK(started);
}

TEST_CASE("The 486 with Award's BIOS has a PS/2 mouse (local)", "[ibmpc][at]") {
  if (!options().firmware("ibmpc.at486-award-bios") || !has_at_firmware() || !std::filesystem::exists(kHardDisk)) {
    SKIP("Local AT ROMs or hard disk unavailable");
  }
  auto session = make({{"model", "at486"}, {"bios_at486", "award"}});
  insert_hard_disk(*session, 1);
  const bool started = run_until(*session, "SMARTDRV", 6000);
  INFO(screen(*session, 80));
  REQUIRE(started);
  run(*session, 200);
  // The BIOS's own calls: start the mouse with packets of three bytes, give it a routine to call (a RETF at 200h),
  // without which it answers with error 5, and turn it on.
  type(*session, "CLS\nDEBUG\nE 200 CB\nA\nMOV AX,C205\nMOV BH,3\nINT 15\nMOV AX,C207\nMOV BX,200\nINT 15\n"
                 "MOV AX,C200\nMOV BH,1\nINT 15\nINT 3\n\nG\n");
  const bool answered = run_until(*session, "INT     3", 600);
  INFO(screen(*session, 80));
  REQUIRE(answered);
  CHECK(screen(*session, 80).find("AX=00") != std::string::npos);
  CHECK(screen(*session, 80).find(" NC\n") != std::string::npos);
}

TEST_CASE("The UltraSound is at 240h beside the Sound Blaster (local)", "[ibmpc][at]") {
  if (!has_at_firmware() || !std::filesystem::exists(kHardDisk)) {
    SKIP("Local AT ROMs or hard disk unavailable");
  }
  auto session = make({{"model", "at486"}, {"ultrasound", "true"}});
  insert_hard_disk(*session, 1);
  REQUIRE(run_until(*session, "SMARTDRV", 7000));
  run(*session, 200);
  // A byte in its memory, as every program looks for it.
  type(*session, "CLS\nDEBUG\nO 343 4C\nO 345 1\nO 343 43\nO 344 12\nO 345 0\nO 343 44\nO 345 0\nO 347 5A\nI 347\n");
  const bool found = run_until(*session, "-i 347\n5A", 400);
  INFO(screen(*session, 80));
  CHECK(found);
}

TEST_CASE("The AT and the clones replay exactly from a state (local)", "[ibmpc][at]") {
  if (!has_at_firmware() || !std::filesystem::exists(kHardDisk)) {
    SKIP("Local AT ROMs or hard disk unavailable");
  }
  for (const std::string_view model : {"5170", "at286", "at386", "at486"}) {
    CAPTURE(model);
    auto session = make({{"model", model.data()},
                         {"coprocessor_at", "fitted"},
                         {"serial", "mouse"},
                         {"ultrasound", model == "at386" ? "true" : "false"}});
    insert_hard_disk(*session, 1);
    run(*session, 1500);
    const auto state = session->save_state();
    const std::uint64_t first = replay_hash(*session);
    session->load_state(state);
    CHECK(replay_hash(*session) == first);
  }
}

} // namespace vitrine::cores

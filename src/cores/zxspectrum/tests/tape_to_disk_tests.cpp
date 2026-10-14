// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "cores/zxspectrum/tools/tape_to_disk.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "emu/services.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

using namespace vitrine;
using devices::plus3dos::FileType;

namespace {

// A .tap block: length, then flag, bytes, checksum.
void tap_block(std::vector<std::uint8_t>& tap, std::vector<std::uint8_t> body) {
  std::uint8_t x = 0;
  for (const auto b : body) {
    x ^= b;
  }
  body.push_back(x);
  tap.push_back(static_cast<std::uint8_t>(body.size() & 0xFF));
  tap.push_back(static_cast<std::uint8_t>(body.size() >> 8));
  tap.insert(tap.end(), body.begin(), body.end());
}

void tap_header(std::vector<std::uint8_t>& tap, int type, std::string name, int length, int p1, int p2) {
  std::vector<std::uint8_t> h{0x00, static_cast<std::uint8_t>(type)};
  name.resize(10, ' ');
  h.insert(h.end(), name.begin(), name.end());
  for (const int v : {length, p1, p2}) {
    h.push_back(static_cast<std::uint8_t>(v & 0xFF));
    h.push_back(static_cast<std::uint8_t>(v >> 8));
  }
  tap_block(tap, h);
}

// A loader and its game, as a ROM-loading tape: 10 LOAD "" CODE : RANDOMIZE USR 32768, and a few
// bytes of code that paint the screen's attributes red and stop.
std::vector<std::uint8_t> loader_tape() {
  const std::vector<std::uint8_t> basic{
      0x00, 0x0A, 0x13, 0x00,                                           // line 10, 19 bytes
      0xEF, '"', '"', 0xAF, ':',                                        // LOAD "" CODE :
      0xF9, 0xC0, '3', '2', '7', '6', '8', 0x0E, 0x00, 0x00, 0x00, 0x80, 0x00,  // RANDOMIZE USR 32768
      0x0D};  // ENTER
  const std::vector<std::uint8_t> code{0x21, 0x00, 0x58, 0x11, 0x01, 0x58, 0x01, 0xFF, 0x02,
                                       0x36, 0x12, 0xED, 0xB0, 0x18, 0xFE};  // fill &5800.. with &12; JR $
  std::vector<std::uint8_t> tap;
  tap_header(tap, 0, "loader", static_cast<int>(basic.size()), 10, static_cast<int>(basic.size()));
  std::vector<std::uint8_t> data{0xFF};
  data.insert(data.end(), basic.begin(), basic.end());
  tap_block(tap, data);
  tap_header(tap, 3, "game", static_cast<int>(code.size()), 32768, 32768);
  data = {0xFF};
  data.insert(data.end(), code.begin(), code.end());
  tap_block(tap, data);
  return tap;
}

} // namespace

TEST_CASE("Tape to disk: a ROM-loading tape is planned as a file copy", "[zx][tape-to-disk]") {
  const auto plan = cores::zx::plan_tape_to_disk(loader_tape());
  CHECK(plan.standard);
  REQUIRE(plan.files.size() == 2u);
  CHECK(plan.files[0].disk_name == "DISK");
  CHECK(plan.files[0].type == FileType::Basic);
  CHECK(plan.files[1].disk_name == "GAME");
  CHECK(plan.files[1].param1 == 32768);
  REQUIRE_FALSE(plan.listing.empty());
  CHECK(plan.listing[0] == "10 LOAD \"GAME\" CODE : RANDOMIZE USR 32768");
}

TEST_CASE("Tape to disk: the disk holds the files with their headers", "[zx][tape-to-disk]") {
  const auto image = cores::zx::make_tape_disk(cores::zx::plan_tape_to_disk(loader_tape()));
  const auto report = devices::analyse_disk(devices::load_disk_image(image));
  CHECK(report.filesystem == "+3DOS");
  CHECK(report.cylinders == 40);
  REQUIRE(report.files.size() == 2u);
  CHECK(report.files[0].name == "DISK");
  CHECK(report.files[0].kind == "BASIC");
  CHECK(report.files[0].autostart == 10);
  CHECK(report.files[1].name == "GAME");
  CHECK(report.files[1].kind == "CODE");
  CHECK(report.files[1].address == 32768);
}

TEST_CASE("Tape to disk: the +3 boots the disk and runs the game", "[zx][tape-to-disk]") {
  const auto image = cores::zx::make_tape_disk(cores::zx::plan_tape_to_disk(loader_tape()));
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", "ZXSpectrum128Plus3");
  host::Session s(*f, sync, emu::SettingsValues(f->settings_schema()), o);
  s.insert_media(1, image, "game.dsk");
  const auto idle = s.make_input();
  for (int i = 0; i < 150; ++i) {
    s.run_frame(idle);
  }
  auto enter = s.make_input();
  const auto buttons = s.controller().buttons();
  for (std::size_t i = 0; i < buttons.size(); ++i) {
    if (buttons[i].name == "Key Return") {
      enter.set_pressed(i, true);  // Loader
    }
  }
  for (int i = 0; i < 3; ++i) {
    s.run_frame(enter);
  }
  for (int i = 0; i < 600; ++i) {
    s.run_frame(idle);
  }
  // the attributes are red paper: the middle of the screen is red
  const auto v = s.core().video();
  const auto px = v.row(v.height / 2)[static_cast<std::size_t>(v.width / 2)];
  const auto r = (px >> 16) & 0xFF;
  const auto g = (px >> 8) & 0xFF;
  CHECK(r > 0x80);
  CHECK(g < 0x40);
}

TEST_CASE("Tape to disk: a turbo or headerless tape needs the snapshot route", "[zx][tape-to-disk]") {
  auto tap = loader_tape();
  tap_block(tap, {0xFF, 1, 2, 3});  // a headerless block
  const auto plan = cores::zx::plan_tape_to_disk(tap);
  CHECK_FALSE(plan.standard);
  CHECK(std::ranges::any_of(plan.notes, [](const std::string& n) { return n.find("headerless") != std::string::npos; }));
  CHECK_THROWS(cores::zx::make_tape_disk(plan));
}

TEST_CASE("+3 directory names from tape names", "[zx][tape-to-disk]") {
  std::set<std::string> used{"DISK"};
  CHECK(devices::plus3dos::directory_name("Robocop  2", used) == "ROBOCOP2");
  CHECK(devices::plus3dos::directory_name("robocop 2", used) == "ROBOCOP1");
  CHECK(devices::plus3dos::directory_name("disk", used) == "DISK1");
  CHECK(devices::plus3dos::directory_name("!!!", used) == "!!!");
  CHECK(devices::plus3dos::directory_name("   ", used) == "FILE");
}

TEST_CASE("Tape to disk: Rebelstar II, converted, loads on the +3 (local)", "[zx][tape-to-disk][local]") {
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/tapes/REB2_PL1_fixed.tap";
  std::error_code ec;
  if (!std::filesystem::exists(path, ec)) {
    SKIP("REB2_PL1_fixed.tap not in tests/data/local/tapes");
  }
  std::ifstream in(path, std::ios::binary);
  const std::vector<std::uint8_t> tape((std::istreambuf_iterator<char>(in)), {});
  const auto plan = cores::zx::plan_tape_to_disk(tape);
  REQUIRE(plan.standard);
  CHECK(plan.screen.has_value());
  const auto image = cores::zx::make_tape_disk(plan);

  const auto* f = cores::find_core("zxspectrum");
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", "ZXSpectrum128Plus3");
  host::Session s(*f, sync, emu::SettingsValues(f->settings_schema()), o);
  s.insert_media(1, image, "rebel.dsk");
  const auto idle = s.make_input();
  for (int i = 0; i < 150; ++i) {
    s.run_frame(idle);
  }
  auto enter = s.make_input();
  const auto buttons = s.controller().buttons();
  for (std::size_t i = 0; i < buttons.size(); ++i) {
    if (buttons[i].name == "Key Return") {
      enter.set_pressed(i, true);
    }
  }
  for (int i = 0; i < 3; ++i) {
    s.run_frame(enter);
  }
  for (int i = 0; i < 850; ++i) {
    s.run_frame(idle);
  }
  // the game's (mostly black) title, not the +3's grey menu or an error
  const auto v = s.core().video();
  int lit = 0;
  for (int y = 0; y < v.height; ++y) {
    for (const auto px : v.row(y)) {
      lit += (px & 0xFFFFFF) != 0 ? 1 : 0;
    }
  }
  CHECK(static_cast<double>(lit) / (v.width * v.height) < 0.5);
}

TEST_CASE("Tape to disk: a loader's music-while-loading doesn't crash the disk load (local)", "[zx][tape-to-disk][local]") {
  // All Hallows runs AGD Musicizer (music from an interrupt routine) between its loads, then loads the
  // game over it. From tape the ROM loads with interrupts off; +3DOS doesn't, so the interrupt ran
  // into the half-loaded game and the +3 reset. The rewritten loader puts IM 1 back first.
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/ulaplus/ALLHallowsULA.tap";
  std::error_code ec;
  if (!std::filesystem::exists(path, ec)) {
    SKIP("ALLHallowsULA.tap not in tests/data/local/ulaplus");
  }
  std::ifstream in(path, std::ios::binary);
  const std::vector<std::uint8_t> tape((std::istreambuf_iterator<char>(in)), {});
  const auto plan = cores::zx::plan_tape_to_disk(tape);
  REQUIRE(plan.standard);
  REQUIRE(plan.listing.size() >= 2);
  CHECK(plan.listing[0].starts_with("0 REM"));
  const bool guarded = std::ranges::any_of(plan.listing, [](const std::string& l) {
    return l.find("RANDOMIZE USR VAL \"PEEK23635+256*PEEK23636+5\": LOAD \"HALLOWU\" CODE") != std::string::npos;
  });
  CHECK(guarded);

  const auto* f = cores::find_core("zxspectrum");
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", "ZXSpectrum128Plus3");
  host::Session s(*f, sync, emu::SettingsValues(f->settings_schema()), o);
  s.insert_media(1, cores::zx::make_tape_disk(plan), "allhallows.dsk");
  const auto& def = s.controller();
  auto enter = s.make_input();
  for (std::size_t b = 0; b < def.buttons().size(); ++b) {
    if (def.buttons()[b].name == "Key Return") {
      enter.set_pressed(b, true);
    }
  }
  const auto idle = s.make_input();
  for (int i = 0; i < 150; ++i) {
    s.run_frame(idle);
  }
  for (int i = 0; i < 4; ++i) {
    s.run_frame(enter);
  }
  for (int i = 0; i < 1800; ++i) {
    s.run_frame(idle);
  }
  // the game's title, running in RAM - not the +3's menu, in ROM
  const auto regs = s.core().service<emu::Debuggable>()->registers();
  std::uint64_t pc = 0;
  for (const auto& r : regs) {
    if (r.name == "PC") {
      pc = r.value;
    }
  }
  CHECK(pc >= 0x4000);
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "cores/zxspectrum/tools/snapshot_to_disk.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;
using cores::zx::Snapshot;

namespace {

// The game: stores its registers at &9000 onwards, paints the attributes with A, and stops.
std::vector<std::uint8_t> game_code() {
  return {0x22, 0x00, 0x90,              // LD (&9000),HL
          0xED, 0x53, 0x02, 0x90,        // LD (&9002),DE
          0xDD, 0x22, 0x04, 0x90,        // LD (&9004),IX
          0xFD, 0x22, 0x06, 0x90,        // LD (&9006),IY
          0xED, 0x43, 0x08, 0x90,        // LD (&9008),BC
          0xED, 0x73, 0x0A, 0x90,        // LD (&900A),SP
          0xD9,                          // EXX
          0x22, 0x0C, 0x90,              // LD (&900C),HL'
          0xED, 0x53, 0x0E, 0x90,        // LD (&900E),DE'
          0xED, 0x43, 0x10, 0x90,        // LD (&9010),BC'
          0xD9,                          // EXX
          0x21, 0x00, 0x58, 0x11, 0x01, 0x58, 0x01, 0xFF, 0x02, 0x77, 0xED, 0xB0,  // attributes := A
          0x18, 0xFE};                   // JR $
}

Snapshot base_snapshot() {
  Snapshot s;
  s.af = 0x1244;  // A: red paper
  s.bc = 0x1111;
  s.de = 0x2222;
  s.hl = 0x3333;
  s.bc_ = 0x4444;
  s.de_ = 0x5555;
  s.hl_ = 0x6666;
  s.ix = 0x7777;
  s.iy = 0x5C3A;
  s.i = 0x3F;
  s.im = 1;
  s.iff1 = s.iff2 = false;
  s.border = 1;
  return s;
}

std::vector<std::uint8_t> bank(std::uint8_t fill = 0) { return std::vector<std::uint8_t>(0x4000, fill); }

struct Booted {
  std::unique_ptr<host::Session> session;
  std::uint8_t peek(const char* domain, int address) {
    auto* d = session->core().service<emu::MemoryDomains>()->find(domain);
    REQUIRE(d != nullptr);
    return d->peek(static_cast<std::uint64_t>(address));
  }
  int word(int address) { return peek("System Bus", address) | (peek("System Bus", address + 1) << 8); }
};

// Boots a +3 with the disk in, and chooses Loader.
Booted boot(const std::vector<std::uint8_t>& image) {
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", "ZXSpectrum128Plus3");
  Booted b{std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), o)};
  auto& s = *b.session;
  s.insert_media(1, image, "game.dsk");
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
  for (int i = 0; i < 2000; ++i) {  // a 128K game takes about 30 seconds
    s.run_frame(idle);
  }
  return b;
}

void check_registers(Booted& b, int sp) {
  CHECK(b.word(0x9000) == 0x3333);
  CHECK(b.word(0x9002) == 0x2222);
  CHECK(b.word(0x9004) == 0x7777);
  CHECK(b.word(0x9006) == 0x5C3A);
  CHECK(b.word(0x9008) == 0x1111);
  CHECK(b.word(0x900A) == sp);
  CHECK(b.word(0x900C) == 0x6666);
  CHECK(b.word(0x900E) == 0x5555);
  CHECK(b.word(0x9010) == 0x4444);
  // the attributes are A, red paper: the middle of the screen is red
  const auto v = b.session->core().video();
  const auto px = v.row(v.height / 2)[static_cast<std::size_t>(v.width / 2)];
  CHECK(((px >> 16) & 0xFF) > 0x80);
  CHECK(((px >> 8) & 0xFF) < 0x40);
}

} // namespace

TEST_CASE("Snapshot to disk: a 48K game is restored on a +3", "[zx][snapshot-to-disk]") {
  auto s = base_snapshot();
  s.banks[5] = bank();
  s.banks[2] = bank();
  s.banks[0] = bank(0xE5);
  (*s.banks[0])[0] = 1;  // not one value throughout, so it is loaded rather than filled
  const auto code = game_code();
  std::ranges::copy(code, s.banks[2]->begin());  // at &8000
  s.pc = 0x8000;
  s.sp = 0x7F00;
  const auto plan = cores::zx::plan_snapshot_disk(s);
  REQUIRE(plan.possible);

  const auto image = cores::zx::make_snapshot_disk(s);
  const auto report = devices::analyse_disk(devices::load_disk_image(image));
  CHECK(report.filesystem == "+3DOS");
  std::vector<std::string> names;
  for (const auto& f : report.files) {
    names.push_back(f.name);
  }
  std::ranges::sort(names);
  CHECK(names == std::vector<std::string>{"BANK0", "BANK2", "BANK5", "DISK", "S1", "SCREEN"});

  auto b = boot(image);
  check_registers(b, 0x7F00);
  CHECK(b.peek("RAM - BANK 0", 0x1234) == 0xE5);
  CHECK(b.peek("RAM - BANK 2", 0x1234) == 0x00);
}

TEST_CASE("Snapshot to disk: a 128K game gets every bank and its paging back", "[zx][snapshot-to-disk]") {
  auto s = base_snapshot();
  s.machine = Snapshot::Machine::K128;
  // every bank in use: a different pattern in each, as a real 128K game's memory is
  for (std::size_t i = 0; i < 8; ++i) {
    s.banks[i] = bank();
    for (std::size_t k = 0; k < 0x4000; ++k) {
      (*s.banks[i])[k] = static_cast<std::uint8_t>((k * (i + 3) + i * 17) & 0xFF);
    }
  }
  std::fill(s.banks[5]->begin(), s.banks[5]->begin() + 0x1800, 0);       // a blank picture
  std::fill(s.banks[5]->begin() + 0x1800, s.banks[5]->begin() + 0x1B00, 0x38);
  // a run the loader's last stage can use: in bank 2, or (when bank 2 has none) in bank 3
  const auto run_bank = static_cast<std::size_t>(GENERATE(2, 3));
  INFO("the free run is in bank " << run_bank);
  std::fill(s.banks[run_bank]->begin() + 0x2000, s.banks[run_bank]->begin() + 0x2100, 0xAA);
  const auto code = game_code();
  std::ranges::copy(code, s.banks[1]->begin());  // bank 1 paged at &C000
  s.port_7ffd = 0x11;                            // RAM 1, 48 BASIC ROM
  s.pc = 0xC000;
  s.sp = 0xBF00;
  s.ay_registers = std::array<std::uint8_t, 16>{1, 2, 3, 4, 5, 6, 7, 0x38, 9, 10, 11, 12, 13, 14, 15, 0};
  const auto plan = cores::zx::plan_snapshot_disk(s);
  REQUIRE(plan.possible);
  CHECK(plan.is_128);
  CHECK(plan.stub_address == (run_bank == 2 ? 0xA000 : 0xE000));

  auto b = boot(cores::zx::make_snapshot_disk(s));
  check_registers(b, 0xBF00);
  static constexpr const char* kNames[] = {"RAM - BANK 0", "RAM - BANK 1", "RAM - BANK 2", "RAM - BANK 3",
                                           "RAM - BANK 4", "RAM - BANK 5 (Screen)", "RAM - BANK 6",
                                           "RAM - BANK 7 (Shadow Screen)"};
  for (std::size_t i = 0; i < 8; ++i) {
    INFO("bank " << i);
    int differ = 0;
    for (int k = 0; k < 0x4000; ++k) {
      differ += b.peek(kNames[i], k) != (*s.banks[i])[static_cast<std::size_t>(k)] ? 1 : 0;
    }
    // the game's own writes: its 18 bytes of registers at &9000 (bank 2) and its attributes (bank
    // 5); and the loader's 25 bytes below SP (bank 2)
    CHECK(differ <= (i == 5 ? 0x300 : i == 2 ? 18 + 25 : 0));
  }
}

TEST_CASE("Snapshot to disk: a game caught in all-RAM paging can't be done", "[zx][snapshot-to-disk]") {
  auto s = base_snapshot();
  s.machine = Snapshot::Machine::Plus3;
  for (std::size_t i = 0; i < 8; ++i) {
    s.banks[i] = bank();
  }
  s.port_1ffd = 0x03;
  s.sp = 0x7F00;
  const auto plan = cores::zx::plan_snapshot_disk(s);
  CHECK_FALSE(plan.possible);
  CHECK(std::ranges::any_of(plan.notes, [](const std::string& n) { return n.find("all-RAM") != std::string::npos; }));
  CHECK_THROWS(cores::zx::make_snapshot_disk(s));
}

TEST_CASE("Snapshot to disk: a running machine is captured as a .z80", "[zx][snapshot-to-disk]") {
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", "ZXSpectrum128");
  host::Session s(*f, sync, emu::SettingsValues(f->settings_schema()), o);
  const auto idle = s.make_input();
  for (int i = 0; i < 100; ++i) {
    s.run_frame(idle);
  }
  auto* exporter = s.core().service<emu::SnapshotExport>();
  REQUIRE(exporter != nullptr);
  CHECK(exporter->snapshot_extension() == "z80");
  CHECK_FALSE(exporter->take_snapshot());
  exporter->request_snapshot();
  s.run_frame(idle);
  const auto z80 = exporter->take_snapshot();
  REQUIRE(z80);
  CHECK_FALSE(exporter->take_snapshot());  // taken once
  const auto snap = cores::zx::read_z80(*z80);
  CHECK(snap.machine == Snapshot::Machine::K128);
  CHECK(snap.im == 1);
  CHECK(snap.iy == 0x5C3A);  // the ROM's system variables pointer
  // the bank at &4000 is the screen: the copyright message's attributes are the 128's white paper
  auto* domains = s.core().service<emu::MemoryDomains>();
  auto* bank5 = domains->find("RAM - BANK 5 (Screen)");
  REQUIRE(bank5 != nullptr);
  int same = 0;
  for (int i = 0; i < 0x4000; ++i) {
    same += (*snap.banks[5])[static_cast<std::size_t>(i)] == bank5->peek(static_cast<std::uint64_t>(i)) ? 1 : 0;
  }
  CHECK(same > 0x3F00);  // a frame on, little has changed
  // and it round-trips through the writer
  const auto again = cores::zx::read_z80(cores::zx::write_z80(snap));
  CHECK(again.pc == snap.pc);
  CHECK(again.sp == snap.sp);
  CHECK(again.r == snap.r);
  CHECK(again.port_7ffd == snap.port_7ffd);
  CHECK(again.banks == snap.banks);
}

TEST_CASE("Snapshot to disk: a stack at the top of memory (SP &0000) is resumed", "[zx][snapshot-to-disk]") {
  // Many games set SP to &0000: the first push writes &FFFF. It was taken for a stack in ROM.
  auto s = base_snapshot();
  s.banks[5] = bank();
  s.banks[2] = bank();
  s.banks[0] = bank(0xE5);
  (*s.banks[0])[0] = 1;
  const auto code = game_code();
  std::ranges::copy(code, s.banks[2]->begin());
  s.pc = 0x8000;
  s.sp = 0x0000;
  const auto plan = cores::zx::plan_snapshot_disk(s);
  REQUIRE(plan.possible);
  auto b = boot(cores::zx::make_snapshot_disk(s));
  check_registers(b, 0x0000);
}

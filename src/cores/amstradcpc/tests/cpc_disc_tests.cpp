// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Ported from CPCHawk's CpcAmsdosFileTests and CpcDiskTests: AMSDOS files put on a disc and run with
// RUN", sideways ROMs fitted and started by name, and a disc image (Shaker's, local) reaching the drive
// without upsetting the frame.

#include "cores/amstradcpc/media.h"
#include "cores/amstradcpc/tests/cpc_test_support.h"

#include <cstring>

using namespace cpc_test;
using cores::cpc::Model;

namespace {

std::vector<std::uint8_t> make_binary(const std::string& name = "MARKER  BIN") {
  const std::vector<std::uint8_t> code = {0x3E, 0x5A, 0x32, 0x00, 0x80, 0x18, 0xFE};
  std::vector<std::uint8_t> h(128, 0);
  std::copy(name.begin(), name.end(), h.begin() + 1);
  h[18] = 2;  // binary
  h[22] = 0x40;  // load at &4000
  h[24] = static_cast<std::uint8_t>(code.size());
  h[27] = 0x40;  // entry &4000
  h[64] = static_cast<std::uint8_t>(code.size());
  int sum = 0;
  for (int i = 0; i <= 66; ++i) {
    sum += h[static_cast<std::size_t>(i)];
  }
  h[67] = static_cast<std::uint8_t>(sum);
  h[68] = static_cast<std::uint8_t>(sum >> 8);
  h.insert(h.end(), code.begin(), code.end());
  return h;
}

std::vector<std::uint8_t> marker_rom(const std::string& name, std::uint8_t marker) {
  std::vector<std::uint8_t> rom(0x4000, 0);
  rom[1] = 1;
  rom[4] = 0x10;
  rom[5] = 0xC0;
  rom[6] = 0xC3;
  rom[7] = 0x20;
  rom[8] = 0xC0;
  std::copy(name.begin(), name.end(), rom.begin() + 0x10);
  rom[0x10 + name.size() - 1] |= 0x80;
  const std::vector<std::uint8_t> code = {0x3E, marker, 0x32, 0x00, 0x80, 0x18, 0xFE};
  std::copy(code.begin(), code.end(), rom.begin() + 0x20);
  return rom;
}

std::size_t slot_of(host::Session& s, const std::string& id) {
  const auto slots = s.core().service<emu::MediaBay>()->slots();
  std::size_t found = slots.size();
  for (std::size_t i = 0; i < slots.size(); ++i) {
    if (slots[i].id == id) {
      found = i;
    }
  }
  INFO("slot " << id);
  REQUIRE(found < slots.size());
  return found;
}

// Frames until RAM at `at` holds `value` (or the limit).
bool wait_for(host::Session& s, std::uint16_t at, std::uint8_t value, int limit) {
  for (int i = 0; i < limit; ++i) {
    if (ram_of(s)[at] == value) {
      return true;
    }
    run(s, 5);
  }
  return ram_of(s)[at] == value;
}

} // namespace

TEST_CASE("CPC AMSDOS: a header is recognised, and a dotted name split", "[amstradcpc][amsdos]") {
  auto file = make_binary();
  CHECK(cores::cpc::amsdos_has_header(file));
  CHECK(cores::cpc::amsdos_name(file) == "MARKER.BIN");
  file[67] ^= 1;
  CHECK_FALSE(cores::cpc::amsdos_has_header(file));
  CHECK_FALSE(cores::cpc::amsdos_has_header(std::vector<std::uint8_t>(512, 0)));
  const auto dotted = make_binary("crtc_r5.bin");
  CHECK(cores::cpc::amsdos_name(dotted) == "CRTC_R5.BIN");
  const auto disk = cores::cpc::amsdos_to_disk(dotted);
  const std::string text(disk.begin(), disk.end());
  CHECK(text.find("CRTC_R5 BIN") != std::string::npos);
}

TEST_CASE("CPC AMSDOS: a binary file runs from the disc it is put on", "[amstradcpc][amsdos]") {
  auto s = boot();
  s->insert_media(slot_of(*s, "drive_a"), make_binary(), "marker.bin");
  run(*s, 250);
  type(*s, "run\"marker");
  CHECK(wait_for(*s, 0x8000, 0x5A, 120));
}

TEST_CASE("CPC ROMs: a sideways ROM starts from its name, and two get a slot each", "[amstradcpc][rom]") {
  std::vector<std::uint8_t> rom(0x4000, 0);
  rom[1] = 1;
  rom[4] = 0x10;
  rom[5] = 0xC0;
  rom[6] = 0xC3;
  rom[7] = 0x20;
  rom[8] = 0xC0;
  std::memcpy(rom.data() + 0x10, "TES", 3);
  rom[0x13] = 'T' | 0x80;
  CHECK(cores::cpc::is_expansion_rom(rom));
  CHECK(cores::cpc::expansion_rom_name(rom) == "TEST");

  for (const auto& [start, marker] : {std::pair{std::string("one"), 0x11}, std::pair{std::string("two"), 0x22}}) {
    auto s = boot();
    s->insert_media(slot_of(*s, "rom"), marker_rom("ONE", 0x11), "one.rom");
    s->insert_media(slot_of(*s, "rom"), marker_rom("TWO", 0x22), "two.rom");
    run(*s, 250);
    type(*s, "|" + start);
    CHECK(wait_for(*s, 0x8000, static_cast<std::uint8_t>(marker), 60));
  }
}

TEST_CASE("CPC disc: Shaker's disc reaches the drive and the frame keeps its length (local)", "[amstradcpc][disc][local]") {
  const auto path = local_dir() / "amstradcpc" / "shaker" / "shaker27.dsk";
  if (!std::filesystem::exists(path)) {
    SKIP("no " << path.string());
  }
  auto s = boot();
  s->insert_media(slot_of(*s, "drive_a"), read_file(path), "shaker27.dsk");
  auto* info = s->core().service<emu::DiskInfo>();
  REQUIRE(info != nullptr);
  const auto report = info->disk_report(0);
  REQUIRE(report.has_value());
  CHECK(report->cylinders > 0);
  run(*s, 100);
  const auto before = cycles_of(*s);
  run(*s, 1);
  const auto delta = cycles_of(*s) - before;
  CHECK(delta > 78'000);
  CHECK(delta < 82'000);
  // and CAT reads its directory
  type(*s, "cat");
  run(*s, 150);
  const auto os = read_file(firmware_dir() / "os6128.rom");
  const auto ram = ram_of(*s);
  INFO(screen_dump(ram, os));
  CHECK(screen_contains(ram, os, "free"));
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 1571 as a component, with its own DOS (Commodore's ROM, local only: these SKIP without it) on a serial bus
// driven by hand at the KERNAL's pace. In its 1541 mode (one side, 1 MHz) it boots, lists and LOADs a D64 and reads
// each zone's sectors; after "U0>M1" (both sides, 2 MHz) it reads a D71's second side with its second head, LOADs
// and SAVEs there. VIA1's track 1 sensor, write protect and a disk change; a state saved mid-LOAD in the fast mode
// carries on to the same bytes.

#include "devices/storage/drives/cbm1571/cbm1571.h"
#include "devices/storage/floppy/media/gcr_disk.h"
#include "support/cbm_drive_host.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace vitrine;
using devices::Cbm1571;
using devices::GcrDisk;

std::vector<std::uint8_t> rom_1571() { return test::read_rom(test::cbm_firmware("c64") / "dos1571-310654-05.bin"); }

// A sector's place in a D71: side 1's tracks 1-35 as a D64's, then side 2's as tracks 36-70.
std::size_t d71_offset(int track, int sector) {
  return track <= 35 ? test::d64_offset(track, sector) : 683 * 256 + test::d64_offset(track - 35, sector);
}

// The second side's program: HELLO's, printing "DSSK OK" instead.
std::vector<std::uint8_t> side2_program() {
  auto prg = test::basic_program();
  prg[10] = 'S';
  return prg;
}

// The test D64 grown a second side (sector patterns throughout), its BAM marked double-sided with side 2's counts
// ($DD-$FF of 18/0) and bitmaps (53/0, which is in use), and a second program, SIDE2, at 36/0.
std::vector<std::uint8_t> make_test_d71() {
  auto d = test::make_test_d64();
  d.resize(1366 * 256, 0);
  for (int t = 36; t <= 70; ++t) {
    for (int s = 0; s < devices::gcr_sectors(t - 35); ++s) {
      auto* sector = d.data() + d71_offset(t, s);
      for (int i = 0; i < 256; ++i) {
        sector[i] = test::sector_pattern(t, s, i);
      }
    }
  }
  auto* bam = d.data() + d71_offset(18, 0);
  bam[3] = 0x80; // double-sided
  auto* bam2 = d.data() + d71_offset(53, 0);
  std::memset(bam2, 0, 256);
  for (int t = 36; t <= 70; ++t) {
    const int sectors = devices::gcr_sectors(t - 35);
    const std::uint32_t used = t == 53 || t == 36 ? 0x1u : 0u; // 53/0 (this bitmap) and 36/0 (SIDE2)
    bam[0xDD + t - 36] = static_cast<std::uint8_t>(sectors - (used != 0 ? 1 : 0));
    const std::uint32_t free = ((1u << sectors) - 1) & ~used;
    bam2[(t - 36) * 3] = static_cast<std::uint8_t>(free);
    bam2[(t - 36) * 3 + 1] = static_cast<std::uint8_t>(free >> 8);
    bam2[(t - 36) * 3 + 2] = static_cast<std::uint8_t>(free >> 16);
  }
  auto* dir = d.data() + d71_offset(18, 1);
  auto* entry = dir + 32;
  entry[2] = 0x82; // PRG, closed
  entry[3] = 36;
  entry[4] = 0;
  std::memset(entry + 5, 0xA0, 16);
  std::memcpy(entry + 5, "SIDE2", 5);
  entry[30] = 1;
  const auto prg = side2_program();
  auto* file = d.data() + d71_offset(36, 0);
  std::memset(file, 0, 256);
  file[1] = static_cast<std::uint8_t>(1 + prg.size());
  std::memcpy(file + 2, prg.data(), prg.size());
  return d;
}

std::optional<std::vector<std::uint8_t>> d71_file(const std::vector<std::uint8_t>& d71, std::string_view name) {
  return test::cbm_file(d71, name, 18, 1, [](int t, int s) { return d71_offset(t, s); });
}

struct Rig {
  Cbm1571 drive;
  test::IecHost<Cbm1571> host;
  std::shared_ptr<GcrDisk> disk;

  explicit Rig(std::vector<std::uint8_t> rom) : drive(Cbm1571::Config{std::move(rom), 8}), host(drive, 8, 2) {
    drive.power_on();
  }
  void insert(const std::vector<std::uint8_t>& image) {
    disk = std::make_shared<GcrDisk>(devices::load_gcr_disk(image));
    drive.insert(disk);
  }
  // the DOS's self-test and its first look for a disk, until the motor stops
  void boot() {
    host.wait(1'500'000);
    for (int i = 0; i < 100 && drive.motor(); ++i) {
      host.wait(100'000);
    }
    host.wait(100'000);
  }
  // the 1571's own mode: both sides, 2 MHz
  void native_mode() {
    REQUIRE(test::dos_command(host, "U0>M1"));
    host.wait(100'000);
  }
};

std::vector<std::uint8_t> save_state(Cbm1571& drive) {
  std::vector<std::byte> blob;
  auto w = emu::StateArchive::writer(blob);
  drive.sync_state(w);
  std::vector<std::uint8_t> out(blob.size());
  std::memcpy(out.data(), blob.data(), blob.size());
  return out;
}

void load_state(Cbm1571& drive, const std::vector<std::uint8_t>& state) {
  std::vector<std::byte> blob(state.size());
  std::memcpy(blob.data(), state.data(), state.size());
  auto r = emu::StateArchive::reader(blob);
  drive.sync_state(r);
}

} // namespace

TEST_CASE("Cbm1571: the DOS boots in 1541 mode and reports itself (local)", "[cbm1571]") {
  const auto rom = rom_1571();
  if (rom.empty()) {
    SKIP("the 1571's ROM is local only (tests/data/local/firmware/c64)");
  }
  Rig rig(rom);
  rig.boot();
  CHECK(test::dos_status(rig.host) == "73,CBM DOS V3.0 1571,00,00");
  CHECK_FALSE(rig.drive.fast());
  CHECK(rig.drive.side() == 0);
  CHECK_FALSE(rig.drive.motor());
}

TEST_CASE("Cbm1571: in 1541 mode a D64 lists, LOADs and reads each zone's sectors (local)", "[cbm1571]") {
  const auto rom = rom_1571();
  if (rom.empty()) {
    SKIP("the 1571's ROM is local only (tests/data/local/firmware/c64)");
  }
  Rig rig(rom);
  const auto d64 = test::make_test_d64();
  rig.insert(d64);
  rig.boot();
  const auto text = test::listing_text(test::dos_load(rig.host, "$"));
  INFO(text);
  CHECK(text.find("0  \"VITRINE         \" VT 2A") != std::string::npos);
  CHECK(text.find("1    \"HELLO\"            PRG") != std::string::npos);
  CHECK(test::dos_load(rig.host, "HELLO") == test::basic_program());
  for (const auto& [track, sector] : {std::pair{1, 20}, {20, 18}, {27, 5}, {35, 16}}) {
    INFO("track " << track << " sector " << sector);
    const auto block = test::dos_block_read(rig.host, track, sector);
    REQUIRE(block.size() == 256);
    CHECK(std::equal(block.begin(), block.end(), d64.data() + test::d64_offset(track, sector)));
    CHECK(rig.drive.half_track() == (track - 1) * 2);
    CHECK(rig.drive.side() == 0);
  }
  CHECK_FALSE(rig.drive.fast());
}

TEST_CASE("Cbm1571: VIA1's track 1 sensor reads 0 only with the head at track 1 (local)", "[cbm1571]") {
  const auto rom = rom_1571();
  if (rom.empty()) {
    SKIP("the 1571's ROM is local only (tests/data/local/firmware/c64)");
  }
  Rig rig(rom);
  rig.insert(test::make_test_d64());
  rig.boot();
  // VIA1 PA0 as the drive's 6502 reads it (M-R $1801)
  test::dos_block_read(rig.host, 1, 0);
  CHECK(rig.drive.half_track() == 0);
  auto pa = test::dos_memory_read(rig.host, 0x1801);
  REQUIRE(pa.size() == 1);
  CHECK((pa[0] & 0x01) == 0);
  test::dos_block_read(rig.host, 2, 0);
  CHECK(rig.drive.half_track() == 2);
  pa = test::dos_memory_read(rig.host, 0x1801);
  REQUIRE(pa.size() == 1);
  CHECK((pa[0] & 0x01) != 0);
}

TEST_CASE("Cbm1571: after U0>M1 the second head reads a D71's second side at 2 MHz (local)", "[cbm1571]") {
  const auto rom = rom_1571();
  if (rom.empty()) {
    SKIP("the 1571's ROM is local only (tests/data/local/firmware/c64)");
  }
  Rig rig(rom);
  const auto d71 = make_test_d71();
  rig.insert(d71);
  rig.boot();
  rig.native_mode();
  CHECK(rig.drive.fast());
  CHECK(test::dos_status(rig.host) == "00, OK,00,00");
  for (const auto& [track, sector] : {std::pair{36, 3}, {55, 18}, {70, 16}, {1, 0}, {53, 0}}) {
    INFO("track " << track << " sector " << sector);
    const auto block = test::dos_block_read(rig.host, track, sector);
    REQUIRE(block.size() == 256);
    CHECK(std::equal(block.begin(), block.end(), d71.data() + d71_offset(track, sector)));
    CHECK(rig.drive.side() == (track > 35 ? 1 : 0));
    CHECK(rig.drive.half_track() == ((track > 35 ? track - 35 : track) - 1) * 2);
  }
  const auto text = test::listing_text(test::dos_load(rig.host, "$"));
  INFO(text);
  CHECK(text.find("\"SIDE2\"") != std::string::npos);
  CHECK(test::dos_load(rig.host, "SIDE2") == side2_program());
  CHECK(test::dos_load(rig.host, "HELLO") == test::basic_program());

  // U0>M0: back to 1541 mode (one side, 1 MHz)
  REQUIRE(test::dos_command(rig.host, "U0>M0"));
  rig.host.wait(100'000);
  CHECK_FALSE(rig.drive.fast());
}

TEST_CASE("Cbm1571: a SAVE in the 1571's mode writes the file back onto a D71 (local)", "[cbm1571]") {
  const auto rom = rom_1571();
  if (rom.empty()) {
    SKIP("the 1571's ROM is local only (tests/data/local/firmware/c64)");
  }
  Rig rig(rom);
  rig.insert(make_test_d71());
  rig.boot();
  rig.native_mode();
  std::vector<std::uint8_t> file = {0x00, 0xC0};
  for (int i = 0; i < 1000; ++i) {
    file.push_back(static_cast<std::uint8_t>(i * 5 + 2));
  }
  REQUIRE(test::dos_save(rig.host, "NEW", file));
  rig.host.wait(500'000);
  CHECK(test::dos_status(rig.host) == "00, OK,00,00");
  CHECK(rig.disk->dirty);
  const auto written = devices::to_d71(*rig.disk);
  CHECK(d71_file(written, "NEW") == std::optional(file));
  CHECK(d71_file(written, "SIDE2") == std::optional(side2_program()));
  CHECK(test::dos_load(rig.host, "NEW") == file);
}

TEST_CASE("Cbm1571: a write-protected disk refuses a SAVE (local)", "[cbm1571]") {
  const auto rom = rom_1571();
  if (rom.empty()) {
    SKIP("the 1571's ROM is local only (tests/data/local/firmware/c64)");
  }
  Rig rig(rom);
  const auto d64 = test::make_test_d64();
  rig.disk = std::make_shared<GcrDisk>(devices::load_gcr_disk(d64));
  rig.disk->write_protected = true;
  rig.drive.insert(rig.disk);
  rig.boot();
  test::dos_save(rig.host, "NEW", {0x00, 0xC0, 1, 2, 3});
  CHECK(test::dos_status(rig.host).rfind("26, WRITE PROTECT ON", 0) == 0);
  CHECK_FALSE(rig.disk->dirty);
  CHECK(devices::to_d64(*rig.disk) == d64);
}

TEST_CASE("Cbm1571: another disk with the same ID put in is seen as a new disk (local)", "[cbm1571]") {
  const auto rom = rom_1571();
  if (rom.empty()) {
    SKIP("the 1571's ROM is local only (tests/data/local/firmware/c64)");
  }
  Rig rig(rom);
  rig.insert(test::make_test_d64("FIRST"));
  rig.boot();
  CHECK(test::listing_text(test::dos_load(rig.host, "$")).find("\"FIRST ") != std::string::npos);
  rig.drive.eject();
  rig.host.wait(500'000);
  rig.insert(test::make_test_d64("SECOND"));
  rig.host.wait(500'000);
  const auto text = test::listing_text(test::dos_load(rig.host, "$"));
  INFO(text);
  CHECK(text.find("\"SECOND ") != std::string::npos);
}

TEST_CASE("Cbm1571: a state saved mid-LOAD in the fast mode carries on to the same bytes, deterministically (local)",
          "[cbm1571]") {
  const auto rom = rom_1571();
  if (rom.empty()) {
    SKIP("the 1571's ROM is local only (tests/data/local/firmware/c64)");
  }
  const auto d71 = make_test_d71();
  Rig a(rom), b(rom);
  for (Rig* r : {&a, &b}) {
    r->insert(d71);
    r->boot();
    r->native_mode();
    REQUIRE(test::dos_open(r->host, 0, "$"));
    REQUIRE(r->host.talk(0x60));
  }
  std::vector<std::uint8_t> got_a, got_b;
  for (int i = 0; i < 40; ++i) {
    got_a.push_back(a.host.receive().value_or(0));
    got_b.push_back(b.host.receive().value_or(0));
  }
  CHECK(got_a == got_b);
  const auto state = save_state(a.drive);
  CHECK(state == save_state(b.drive));

  Rig c(rom);
  c.insert(d71);
  load_state(c.drive, state);
  CHECK(c.drive.fast());
  CHECK(save_state(c.drive) == state);
  c.host.atn = a.host.atn;
  c.host.clk = a.host.clk;
  c.host.data = a.host.data;
  auto got_c = got_a;
  for (Rig* r : {&a, &c}) {
    auto& got = r == &a ? got_a : got_c;
    while ((r->host.status & test::kStatusEoi) == 0 && got.size() < 4000) {
      const auto v = r->host.receive();
      REQUIRE(v.has_value());
      got.push_back(*v);
    }
    r->host.untalk();
  }
  CHECK(got_c == got_a);
  CHECK(test::listing_text(got_a).find("\"SIDE2\"") != std::string::npos);
  CHECK(save_state(a.drive) == save_state(c.drive));
}

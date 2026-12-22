// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 1581 as a component, with its own DOS (Commodore's ROM, local only: these SKIP without it) on a serial bus
// driven by hand at the KERNAL's pace: it boots, lists a D81 made here and LOADs from it, its WD1772 reads the
// 3.5" disk's MFM sectors on both sides of all 80 cylinders, a SAVE writes back, write protect is refused, a disk
// change is seen through /DISK CHANGE, and a state saved mid-LOAD carries on to the same bytes.

#include "devices/storage/drives/cbm1581/cbm1581.h"
#include "devices/storage/floppy/formats/d81/d81.h"
#include "devices/storage/floppy/media/flux_disk.h"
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
using devices::Cbm1581;
using devices::FluxDisk;

std::vector<std::uint8_t> rom_1581() { return test::read_rom(test::cbm_firmware("c64") / "dos1581-318045-02.bin"); }

std::size_t d81_offset(int track, int sector) {
  return (static_cast<std::size_t>(track - 1) * 40 + static_cast<std::size_t>(sector)) * 256;
}

// An 800K D81 as the 1581's DOS formats it, every sector holding its pattern: the header at 40/0 (`name`, ID "VT",
// DOS "3D"), the BAM at 40/1 and 40/2, the directory at 40/3, and HELLO at 39/0.
std::vector<std::uint8_t> make_test_d81(std::string_view name = "VITRINE81") {
  std::vector<std::uint8_t> d(80 * 40 * 256, 0);
  for (int t = 1; t <= 80; ++t) {
    for (int s = 0; s < 40; ++s) {
      for (int i = 0; i < 256; ++i) {
        d[d81_offset(t, s) + static_cast<std::size_t>(i)] = test::sector_pattern(t, s, i);
      }
    }
  }
  auto* header = d.data() + d81_offset(40, 0);
  std::memset(header, 0, 256);
  header[0] = 40;
  header[1] = 3;
  header[2] = 'D';
  std::memset(header + 4, 0xA0, 0x19);
  std::memcpy(header + 4, name.data(), name.size());
  header[0x16] = 'V';
  header[0x17] = 'T';
  header[0x19] = '3';
  header[0x1A] = 'D';
  for (int side = 0; side < 2; ++side) {
    auto* bam = d.data() + d81_offset(40, 1 + side);
    std::memset(bam, 0, 256);
    bam[0] = side == 0 ? 40 : 0;
    bam[1] = side == 0 ? 2 : 0xFF;
    bam[2] = 'D';
    bam[3] = 0xBB;
    bam[4] = 'V';
    bam[5] = 'T';
    bam[6] = 0xC0;
    for (int t = 0; t < 40; ++t) {
      const int track = side * 40 + t + 1;
      auto* entry = bam + 0x10 + t * 6;
      std::memset(entry + 1, 0xFF, 5);
      entry[0] = 40;
      if (track == 40) {
        entry[0] = 36;
        entry[1] = 0xF0; // the header, the BAM and the directory
      } else if (track == 39) {
        entry[0] = 39;
        entry[1] = 0xFE; // HELLO
      }
    }
  }
  auto* dir = d.data() + d81_offset(40, 3);
  std::memset(dir, 0, 256);
  dir[1] = 0xFF;
  dir[2] = 0x82; // PRG, closed
  dir[3] = 39;
  dir[4] = 0;
  std::memset(dir + 5, 0xA0, 16);
  std::memcpy(dir + 5, "HELLO", 5);
  dir[30] = 1;
  const auto prg = test::basic_program();
  auto* file = d.data() + d81_offset(39, 0);
  std::memset(file, 0, 256);
  file[1] = static_cast<std::uint8_t>(1 + prg.size());
  std::memcpy(file + 2, prg.data(), prg.size());
  return d;
}

std::optional<std::vector<std::uint8_t>> d81_file(const std::vector<std::uint8_t>& d81, std::string_view name) {
  return test::cbm_file(d81, name, 40, 3, [](int t, int s) { return d81_offset(t, s); });
}

struct Rig {
  Cbm1581 drive;
  test::IecHost<Cbm1581> host;
  std::shared_ptr<FluxDisk> disk;

  explicit Rig(std::vector<std::uint8_t> rom, int device = 8)
      : drive(Cbm1581::Config{std::move(rom), device}), host(drive, device, 2) {
    drive.power_on();
  }
  void insert(const std::vector<std::uint8_t>& d81, bool protect = false) {
    disk = std::make_shared<FluxDisk>(devices::load_d81(d81));
    disk->write_protected = protect;
    drive.insert(disk);
  }
  // the DOS's self-test and its first look for a disk, until the motor stops (or three seconds: with no disk in,
  // the 1581 keeps its motor turning)
  void boot() {
    host.wait(1'500'000);
    for (int i = 0; i < 30 && drive.motor(); ++i) {
      host.wait(100'000);
    }
    host.wait(100'000);
  }
};

std::vector<std::uint8_t> save_state(Cbm1581& drive) {
  std::vector<std::byte> blob;
  auto w = emu::StateArchive::writer(blob);
  drive.sync_state(w);
  std::vector<std::uint8_t> out(blob.size());
  std::memcpy(out.data(), blob.data(), blob.size());
  return out;
}

void load_state(Cbm1581& drive, const std::vector<std::uint8_t>& state) {
  std::vector<std::byte> blob(state.size());
  std::memcpy(blob.data(), state.data(), state.size());
  auto r = emu::StateArchive::reader(blob);
  drive.sync_state(r);
}

} // namespace

TEST_CASE("Cbm1581: the DOS boots and reports itself on the error channel (local)", "[cbm1581]") {
  const auto rom = rom_1581();
  if (rom.empty()) {
    SKIP("the 1581's ROM is local only (tests/data/local/firmware/c64)");
  }
  Rig rig(rom);
  rig.boot();
  CHECK(test::dos_status(rig.host) == "73,COPYRIGHT CBM DOS V10 1581,00,00");
  CHECK(test::dos_status(rig.host) == "00, OK,00,00");
}

TEST_CASE("Cbm1581: a D81 lists and a program LOADs over the serial bus (local)", "[cbm1581]") {
  const auto rom = rom_1581();
  if (rom.empty()) {
    SKIP("the 1581's ROM is local only (tests/data/local/firmware/c64)");
  }
  Rig rig(rom);
  rig.insert(make_test_d81());
  rig.boot();
  const auto listing = test::dos_load(rig.host, "$");
  const auto text = test::listing_text(listing);
  INFO(text);
  REQUIRE(listing.size() > 32);
  CHECK(text.find("0  \"VITRINE81       \" VT 3D") != std::string::npos);
  CHECK(text.find("1    \"HELLO\"            PRG") != std::string::npos);
  CHECK(text.find("3159 BLOCKS FREE.") != std::string::npos); // 3160 less track 40's and HELLO's
  CHECK(rig.drive.cylinder() == 39);                          // track 40
  CHECK(test::dos_load(rig.host, "HELLO") == test::basic_program());
  CHECK(test::dos_status(rig.host) == "00, OK,00,00");
  CHECK(test::dos_load(rig.host, "NOTHERE").empty());
  CHECK(test::dos_status(rig.host) == "62, FILE NOT FOUND,00,00");
}

TEST_CASE("Cbm1581: the WD1772 reads the sector asked for on both sides of any cylinder (local)", "[cbm1581]") {
  const auto rom = rom_1581();
  if (rom.empty()) {
    SKIP("the 1581's ROM is local only (tests/data/local/firmware/c64)");
  }
  Rig rig(rom);
  const auto d81 = make_test_d81();
  rig.insert(d81);
  rig.boot();
  // sectors 0-19 are on the first side, 20-39 on the second (two 256-byte sectors to each 512-byte MFM sector)
  for (const auto& [track, sector] : {std::pair{1, 0}, {1, 39}, {2, 21}, {40, 3}, {41, 10}, {79, 30}, {80, 19}}) {
    INFO("track " << track << " sector " << sector);
    const auto block = test::dos_block_read(rig.host, track, sector);
    CHECK(test::dos_status(rig.host) == "00, OK,00,00");
    REQUIRE(block.size() == 256);
    CHECK(std::equal(block.begin(), block.end(), d81.data() + d81_offset(track, sector)));
    CHECK(rig.drive.cylinder() == track - 1);
  }
  test::dos_block_read(rig.host, 81, 0);
  CHECK(test::dos_status(rig.host) == "66,ILLEGAL TRACK OR SECTOR,81,00");
}

TEST_CASE("Cbm1581: a SAVE writes the file back onto the D81 (local)", "[cbm1581]") {
  const auto rom = rom_1581();
  if (rom.empty()) {
    SKIP("the 1581's ROM is local only (tests/data/local/firmware/c64)");
  }
  Rig rig(rom);
  rig.insert(make_test_d81());
  rig.boot();
  std::vector<std::uint8_t> file = {0x00, 0xC0};
  for (int i = 0; i < 800; ++i) {
    file.push_back(static_cast<std::uint8_t>(i * 7 + 3));
  }
  REQUIRE(test::dos_save(rig.host, "NEW", file));
  rig.host.wait(500'000);
  CHECK(test::dos_status(rig.host) == "00, OK,00,00");
  CHECK(rig.disk->has_writes());
  const auto written = devices::to_d81(*rig.disk);
  CHECK(d81_file(written, "NEW") == std::optional(file));
  CHECK(d81_file(written, "HELLO") == std::optional(test::basic_program()));
  CHECK(test::dos_load(rig.host, "NEW") == file);
}

TEST_CASE("Cbm1581: a write-protected disk refuses a SAVE (local)", "[cbm1581]") {
  const auto rom = rom_1581();
  if (rom.empty()) {
    SKIP("the 1581's ROM is local only (tests/data/local/firmware/c64)");
  }
  Rig rig(rom);
  const auto d81 = make_test_d81();
  rig.insert(d81, true);
  rig.boot();
  const auto pb = test::dos_memory_read(rig.host, 0x4001); // CIA PB6 as the DOS reads it: write protect
  REQUIRE(pb.size() == 1);
  CHECK((pb[0] & 0x40) == 0);
  test::dos_save(rig.host, "NEW", {0x00, 0xC0, 1, 2, 3});
  CHECK(test::dos_status(rig.host).rfind("26, WRITE PROTECT ON", 0) == 0);
  CHECK_FALSE(rig.disk->has_writes());
  CHECK(devices::to_d81(*rig.disk) == d81);
}

TEST_CASE("Cbm1581: a disk change is seen through /DISK CHANGE (local)", "[cbm1581]") {
  const auto rom = rom_1581();
  if (rom.empty()) {
    SKIP("the 1581's ROM is local only (tests/data/local/firmware/c64)");
  }
  Rig rig(rom);
  rig.insert(make_test_d81("FIRST"));
  rig.boot();
  CHECK(test::listing_text(test::dos_load(rig.host, "$")).find("\"FIRST ") != std::string::npos);
  // CIA PA7 as the DOS reads it: high since the DOS stepped with the disk in; low from an eject
  auto pa = test::dos_memory_read(rig.host, 0x4000);
  REQUIRE(pa.size() == 1);
  CHECK((pa[0] & 0x80) != 0);
  rig.drive.eject();
  rig.host.wait(300'000);
  pa = test::dos_memory_read(rig.host, 0x4000);
  REQUIRE(pa.size() == 1);
  CHECK((pa[0] & 0x80) == 0);
  rig.insert(make_test_d81("SECOND"));
  rig.host.wait(300'000);
  const auto text = test::listing_text(test::dos_load(rig.host, "$"));
  INFO(text);
  CHECK(text.find("\"SECOND ") != std::string::npos);
}

TEST_CASE("Cbm1581: the jumpers set the device number (local)", "[cbm1581]") {
  const auto rom = rom_1581();
  if (rom.empty()) {
    SKIP("the 1581's ROM is local only (tests/data/local/firmware/c64)");
  }
  Rig rig(rom, 10);
  rig.boot();
  CHECK(test::dos_status(rig.host).rfind("73,", 0) == 0);
  test::IecHost<Cbm1581> other(rig.drive, 8, 2);
  CHECK(test::dos_status(other).empty());
}

TEST_CASE("Cbm1581: a state saved mid-LOAD carries on to the same bytes, deterministically (local)", "[cbm1581]") {
  const auto rom = rom_1581();
  if (rom.empty()) {
    SKIP("the 1581's ROM is local only (tests/data/local/firmware/c64)");
  }
  const auto d81 = make_test_d81();
  Rig a(rom), b(rom);
  for (Rig* r : {&a, &b}) {
    r->insert(d81);
    r->boot();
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
  c.insert(d81);
  load_state(c.drive, state);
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
  CHECK(test::listing_text(got_a).find("\"HELLO\"") != std::string::npos);
  CHECK(save_state(a.drive) == save_state(c.drive));
}

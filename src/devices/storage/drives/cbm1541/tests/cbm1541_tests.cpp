// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 1541 as a component. Its head and read/write electronics (CbmGcrHead) on a D64 made here: SYNC, the GCR of
// the headers and data blocks, the four bit rates, the stepper and writing. Then the whole drive with its own DOS
// (Commodore's ROMs, local only: these SKIP without them) on a serial bus driven by hand at the KERNAL's pace: it
// boots, lists the directory, LOADs and SAVEs, reads the right sector of each speed zone, answers write protect
// and a disk change, takes its device number from the jumpers, and a state saved mid-LOAD carries on.

#include "devices/storage/drives/cbm1541/cbm1541.h"
#include "devices/storage/drives/cbm1541/gcr_head.h"
#include "devices/storage/floppy/media/gcr_disk.h"
#include "support/cbm_drive_host.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace vitrine;
using devices::Cbm1541;
using devices::CbmGcrHead;
using devices::GcrDisk;

// ---- the head alone ----

// The head stepped to a half-track, a phase at a time (each phase is the half-track's lowest two bits).
void step_to(CbmGcrHead& head, int half_track) {
  for (int guard = 0; guard < 200 && head.half_track() != half_track; ++guard) {
    const int dir = half_track > head.half_track() ? 1 : -1;
    head.step((head.half_track() + dir) & 3);
  }
}

// What the head reads: each run of bytes after a SYNC, with the microsecond its first byte came.
struct Block {
  std::uint64_t at = 0;
  std::vector<std::uint8_t> bytes;
};

std::vector<Block> read_blocks(CbmGcrHead& head, int zone, int microseconds) {
  std::vector<Block> blocks;
  bool in_sync = false, was_ready = false;
  for (int us = 0; us < microseconds; ++us) {
    head.rotate(16, true, zone, false, 0);
    if (head.sync()) {
      in_sync = true;
    } else if (head.byte_ready() && !was_ready) {
      if (in_sync) {
        blocks.push_back({static_cast<std::uint64_t>(us), {}});
        in_sync = false;
      }
      if (!blocks.empty()) {
        blocks.back().bytes.push_back(head.read_byte());
      }
    }
    was_ready = head.byte_ready();
  }
  return blocks;
}

struct Header {
  int sector = 0, track = 0;
  std::uint8_t id1 = 0, id2 = 0;
  bool checksum_ok = false;
};

// A header block's ten GCR bytes ($08, checksum, sector, track, ID2, ID1, $0F, $0F); nothing if it isn't one.
std::optional<Header> decode_header(const Block& b) {
  if (b.bytes.size() < 10) {
    return std::nullopt;
  }
  std::uint8_t raw[8];
  if (!devices::gcr_decode5(b.bytes.data(), raw) || !devices::gcr_decode5(b.bytes.data() + 5, raw + 4) ||
      raw[0] != 0x08) {
    return std::nullopt;
  }
  Header h;
  h.sector = raw[2];
  h.track = raw[3];
  h.id2 = raw[4];
  h.id1 = raw[5];
  h.checksum_ok = raw[1] == (raw[2] ^ raw[3] ^ raw[4] ^ raw[5]);
  return h;
}

std::shared_ptr<GcrDisk> test_disk(const std::vector<std::uint8_t>& d64 = test::make_test_d64()) {
  return std::make_shared<GcrDisk>(devices::load_gcr_disk(d64));
}

} // namespace

TEST_CASE("Cbm1541: the head reads every sector of a track: SYNC, the header and the data block in GCR", "[cbm1541]") {
  const auto d64 = test::make_test_d64();
  CbmGcrHead head;
  head.power_on();
  head.insert(test_disk(d64));
  for (const int track : {1, 18, 25, 35}) {
    INFO("track " << track);
    step_to(head, (track - 1) * 2);
    REQUIRE(head.half_track() == (track - 1) * 2);
    const auto blocks = read_blocks(head, devices::gcr_zone(track), 230'000); // more than a revolution
    std::map<int, std::vector<std::uint8_t>> sectors;
    for (std::size_t i = 0; i + 1 < blocks.size(); ++i) {
      const auto h = decode_header(blocks[i]);
      if (!h) {
        continue;
      }
      CHECK(h->track == track);
      CHECK(h->checksum_ok);
      CHECK(h->id1 == 'V');
      CHECK(h->id2 == 'T');
      if (i + 2 == blocks.size()) {
        continue; // (the last data block, cut off where the reading stopped)
      }
      // the data block after it: $07, the 256 bytes, their checksum
      REQUIRE(blocks[i + 1].bytes.size() >= 325);
      std::uint8_t data[260];
      REQUIRE(devices::gcr_decode_block(blocks[i + 1].bytes.data(), data));
      CHECK(data[0] == 0x07);
      std::uint8_t sum = 0;
      for (int k = 1; k <= 256; ++k) {
        sum = static_cast<std::uint8_t>(sum ^ data[k]);
      }
      CHECK(data[257] == sum);
      sectors[h->sector] = std::vector<std::uint8_t>(data + 1, data + 257);
    }
    REQUIRE(static_cast<int>(sectors.size()) == devices::gcr_sectors(track));
    for (const auto& [sector, bytes] : sectors) {
      const auto* expected = d64.data() + test::d64_offset(track, sector);
      CHECK(std::equal(bytes.begin(), bytes.end(), expected));
    }
  }
}

TEST_CASE("Cbm1541: a revolution takes 200 ms at each speed zone's bit rate", "[cbm1541]") {
  CbmGcrHead head;
  head.power_on();
  head.insert(test_disk());
  for (const int track : {1, 18, 25, 31}) {
    INFO("track " << track);
    step_to(head, (track - 1) * 2);
    const auto blocks = read_blocks(head, devices::gcr_zone(track), 450'000);
    std::vector<std::uint64_t> sector0;
    for (const auto& b : blocks) {
      if (const auto h = decode_header(b); h && h->sector == 0) {
        sector0.push_back(b.at);
      }
    }
    REQUIRE(sector0.size() >= 2);
    const auto period = sector0[1] - sector0[0];
    CHECK(period > 199'000); // 300 rpm, as the DOS formats a track at the zone's rate
    CHECK(period < 201'000);
  }
}

TEST_CASE("Cbm1541: the stepper moves the head half a track a phase, and knocks at track 1", "[cbm1541]") {
  CbmGcrHead head;
  head.power_on();
  CHECK(head.half_track() == 34); // track 18
  head.step(3);
  CHECK(head.half_track() == 35);
  head.step(0);
  CHECK(head.half_track() == 36);
  head.step(0); // the same phase: no move
  CHECK(head.half_track() == 36);
  head.step(2); // two phases on: the rotor can't tell which way, no move
  CHECK(head.half_track() == 36);
  head.step(0); // (back to the phase the head sits at)
  CHECK(head.half_track() == 36);
  CHECK(head.take_steps() == 2);
  CHECK(head.take_steps() == 0);
  step_to(head, 0);
  CHECK(head.take_steps() == -36);
  CHECK_FALSE(head.take_bump());
  // stepping on out past track 1, as the DOS's bump does: the phase beyond pulls the head against the stop; the
  // next, opposite the head's own, does nothing; the one after pulls it in half a track, and the next back out
  head.step(3);
  CHECK(head.half_track() == 0);
  CHECK(head.take_bump());
  CHECK_FALSE(head.take_bump());
  head.step(2);
  CHECK(head.half_track() == 0);
  head.step(1);
  CHECK(head.half_track() == 1);
  head.step(0);
  CHECK(head.half_track() == 0);
  head.step(3);
  CHECK(head.take_bump());
  // and from the stop the phases step it in from where it is
  head.step(0);
  CHECK(head.half_track() == 0);
  head.step(1);
  CHECK(head.half_track() == 1);
  step_to(head, 200);
  CHECK(head.half_track() == GcrDisk::kHalfTracks - 1);
}

TEST_CASE("Cbm1541: the head writes bytes that read back; a write-protected disk keeps its bits", "[cbm1541]") {
  const std::vector<std::uint8_t> pattern = {0x52, 0x55, 0xAA, 0x5A, 0x96, 0x69};
  for (const bool protect : {false, true}) {
    INFO("write protected " << protect);
    auto disk = test_disk();
    disk->write_protected = protect;
    CbmGcrHead head;
    head.power_on();
    head.insert(disk);
    const int zone = devices::gcr_zone(18);
    read_blocks(head, zone, 5000);
    // a sync (five $FF) and the pattern, a byte each BYTE READY, then a gap
    std::vector<std::uint8_t> out(8, 0xFF);
    out.insert(out.end(), pattern.begin(), pattern.end());
    out.insert(out.end(), 4, 0x55);
    std::size_t next = 0;
    bool was_ready = false;
    while (next < out.size()) {
      head.rotate(16, true, zone, true, out[next]);
      if (head.byte_ready() && !was_ready) {
        ++next;
      }
      was_ready = head.byte_ready();
    }
    CHECK(head.writing());
    for (int us = 0; us < 10; ++us) {
      head.rotate(16, true, zone, false, 0);
    }
    CHECK_FALSE(head.writing());
    CHECK(disk->changes == 1); // the write gate closing
    CHECK(disk->dirty == !protect);
    bool found = false;
    for (const auto& b : read_blocks(head, zone, 220'000)) {
      found =
          found || (b.bytes.size() >= pattern.size() && std::equal(pattern.begin(), pattern.end(), b.bytes.begin()));
    }
    CHECK(found == !protect);
  }
}

// ---- the drive with its DOS ----

namespace {

std::vector<std::uint8_t> rom_1541ii() { return test::read_rom(test::cbm_firmware("c64") / "1541-II.251968-03.bin"); }

// The first 1541's two halves, $C000 and $E000.
std::vector<std::uint8_t> rom_1541() {
  auto rom = test::read_rom(test::cbm_firmware("c64") / "1541-c000.325302-01.bin");
  const auto high = test::read_rom(test::cbm_firmware("c64") / "1541-e000.901229-05.bin");
  if (rom.size() != 0x2000 || high.size() != 0x2000) {
    return {};
  }
  rom.insert(rom.end(), high.begin(), high.end());
  return rom;
}

struct Rig {
  Cbm1541 drive;
  test::IecHost<Cbm1541> host;
  std::shared_ptr<GcrDisk> disk;

  explicit Rig(std::vector<std::uint8_t> rom, int device = 8)
      : drive(Cbm1541::Config{std::move(rom), device}), host(drive, device, 1) {
    drive.power_on();
  }
  void insert(const std::vector<std::uint8_t>& d64) {
    disk = test_disk(d64);
    drive.insert(disk);
  }
  void boot() { host.wait(1'500'000); } // the DOS's self-test and its reset of the bus
};

std::vector<std::uint8_t> save_state(Cbm1541& drive) {
  std::vector<std::byte> blob;
  auto w = emu::StateArchive::writer(blob);
  drive.sync_state(w);
  std::vector<std::uint8_t> out(blob.size());
  std::memcpy(out.data(), blob.data(), blob.size());
  return out;
}

} // namespace

TEST_CASE("Cbm1541: the DOS boots and reports itself on the error channel (local)", "[cbm1541]") {
  for (const auto& [name, rom] : {std::pair{"1541-II", rom_1541ii()}, std::pair{"1541", rom_1541()}}) {
    if (rom.empty()) {
      SKIP("the 1541's ROMs are local only (tests/data/local/firmware/c64)");
    }
    INFO(name);
    Rig rig(rom);
    rig.boot();
    CHECK_FALSE(rig.drive.motor());
    CHECK_FALSE(rig.drive.led());
    CHECK(test::dos_status(rig.host) == "73,CBM DOS V2.6 1541,00,00");
    const auto again = test::dos_status(rig.host);
    INFO(again.size() << " bytes, the first " << (again.empty() ? 0 : static_cast<int>(again[0])));
    CHECK(again == "00, OK,00,00");
  }
}

TEST_CASE("Cbm1541: ATN is answered on DATA by the hardware before the DOS (local)", "[cbm1541]") {
  const auto rom = rom_1541ii();
  if (rom.empty()) {
    SKIP("the 1541's ROMs are local only (tests/data/local/firmware/c64)");
  }
  Rig rig(rom);
  rig.boot();
  CHECK_FALSE(rig.host.data_line()); // idle: nothing on the bus
  CHECK_FALSE(rig.host.clk_line());
  rig.host.atn = true;
  rig.host.clk = true;
  CHECK(rig.host.data_line()); // at once, through the 7486: ATN against the acknowledge
  rig.host.wait(1000);
  CHECK(rig.host.data_line()); // the DOS holds it: a listener is there
  rig.host.atn = false;
  rig.host.clk = false;
  rig.host.wait(1000);
  CHECK_FALSE(rig.host.data_line()); // nobody addressed: it lets go
}

TEST_CASE("Cbm1541: LOAD\"$\" and LOAD a program over the serial bus at the KERNAL's pace (local)", "[cbm1541]") {
  const auto rom = rom_1541ii();
  if (rom.empty()) {
    SKIP("the 1541's ROMs are local only (tests/data/local/firmware/c64)");
  }
  Rig rig(rom);
  rig.insert(test::make_test_d64());
  rig.boot();
  const auto listing = test::dos_load(rig.host, "$");
  REQUIRE(listing.size() > 32);
  CHECK(listing[0] == 0x01); // loads at $0401
  CHECK(listing[1] == 0x04);
  const auto text = test::listing_text(listing);
  INFO(text);
  CHECK(text.find("0  \"VITRINE         \" VT 2A") != std::string::npos);
  CHECK(text.find("1    \"HELLO\"            PRG") != std::string::npos);
  CHECK(text.find("663 BLOCKS FREE.") != std::string::npos);
  CHECK(rig.drive.half_track() == 34); // the directory's track 18

  CHECK(test::dos_load(rig.host, "HELLO") == test::basic_program());
  CHECK(test::dos_status(rig.host) == "00, OK,00,00");
  CHECK(test::dos_load(rig.host, "NOTHERE").empty());
  CHECK(test::dos_status(rig.host) == "62, FILE NOT FOUND,00,00");
  CHECK_FALSE(rig.disk->dirty); // reading writes nothing
}

TEST_CASE("Cbm1541: the head steps to the right track and reads the sector asked for, in every zone (local)",
          "[cbm1541]") {
  const auto rom = rom_1541ii();
  if (rom.empty()) {
    SKIP("the 1541's ROMs are local only (tests/data/local/firmware/c64)");
  }
  Rig rig(rom);
  const auto d64 = test::make_test_d64();
  rig.insert(d64);
  rig.boot();
  for (const auto& [track, sector] : {std::pair{1, 0}, {1, 20}, {20, 18}, {27, 5}, {35, 16}, {18, 1}}) {
    INFO("track " << track << " sector " << sector);
    const auto block = test::dos_block_read(rig.host, track, sector);
    CHECK(test::dos_status(rig.host) == "00, OK,00,00");
    REQUIRE(block.size() == 256);
    CHECK(std::equal(block.begin(), block.end(), d64.data() + test::d64_offset(track, sector)));
    CHECK(rig.drive.half_track() == (track - 1) * 2);
  }
  // a sector the track doesn't have
  test::dos_block_read(rig.host, 31, 17);
  CHECK(test::dos_status(rig.host) == "66,ILLEGAL TRACK OR SECTOR,31,17");
}

TEST_CASE("Cbm1541: a SAVE writes the file back onto the disk (local)", "[cbm1541]") {
  const auto rom = rom_1541ii();
  if (rom.empty()) {
    SKIP("the 1541's ROMs are local only (tests/data/local/firmware/c64)");
  }
  Rig rig(rom);
  rig.insert(test::make_test_d64());
  rig.boot();
  std::vector<std::uint8_t> file = {0x00, 0xC0};
  for (int i = 0; i < 600; ++i) {
    file.push_back(static_cast<std::uint8_t>(i * 3 + 1)); // three blocks
  }
  REQUIRE(test::dos_save(rig.host, "NEW", file));
  rig.host.wait(500'000);
  CHECK(test::dos_status(rig.host) == "00, OK,00,00");
  CHECK(rig.disk->dirty);
  CHECK(rig.disk->changes > 0);
  const auto written = devices::to_d64(*rig.disk);
  CHECK(test::d64_file(written, "HELLO") == std::optional(test::basic_program()));
  CHECK(test::d64_file(written, "NEW") == std::optional(file));
  // and the drive reads it back
  CHECK(test::dos_load(rig.host, "NEW") == file);
  const auto text = test::listing_text(test::dos_load(rig.host, "$"));
  INFO(text);
  CHECK(text.find("660 BLOCKS FREE.") != std::string::npos); // 663 (track 18 is not counted), less NEW's three
}

TEST_CASE("Cbm1541: a write-protected disk refuses a SAVE (local)", "[cbm1541]") {
  const auto rom = rom_1541ii();
  if (rom.empty()) {
    SKIP("the 1541's ROMs are local only (tests/data/local/firmware/c64)");
  }
  Rig rig(rom);
  auto d64 = test::make_test_d64();
  rig.disk = test_disk(d64);
  rig.disk->write_protected = true;
  rig.drive.insert(rig.disk);
  rig.boot();
  const auto pb = test::dos_memory_read(rig.host, 0x1C00); // VIA2 PB4 as the DOS reads it: the notch covered
  REQUIRE(pb.size() == 1);
  CHECK((pb[0] & 0x10) == 0);
  test::dos_save(rig.host, "NEW", {0x00, 0xC0, 1, 2, 3});
  CHECK(test::dos_status(rig.host).rfind("26, WRITE PROTECT ON", 0) == 0);
  CHECK_FALSE(rig.disk->dirty);
  CHECK(devices::to_d64(*rig.disk) == d64);
}

TEST_CASE("Cbm1541: another disk with the same ID put in is seen as a new disk (local)", "[cbm1541]") {
  const auto rom = rom_1541ii();
  if (rom.empty()) {
    SKIP("the 1541's ROMs are local only (tests/data/local/firmware/c64)");
  }
  Rig rig(rom);
  rig.insert(test::make_test_d64("FIRST"));
  rig.boot();
  CHECK(test::listing_text(test::dos_load(rig.host, "$")).find("\"FIRST ") != std::string::npos);
  // the second disk: its own name and a file saved to it, the same ID
  auto second = test::make_test_d64("SECOND");
  rig.drive.eject();
  rig.host.wait(500'000);
  rig.insert(second);
  rig.host.wait(500'000);
  const auto text = test::listing_text(test::dos_load(rig.host, "$"));
  INFO(text);
  CHECK(text.find("\"SECOND ") != std::string::npos);
  // a SAVE now allocates from the second disk's BAM
  REQUIRE(test::dos_save(rig.host, "NEW", {0x00, 0xC0, 1, 2, 3}));
  rig.host.wait(500'000);
  CHECK(test::dos_status(rig.host) == "00, OK,00,00");
  const auto written = devices::to_d64(*rig.disk);
  CHECK(test::d64_file(written, "NEW") == std::optional(std::vector<std::uint8_t>{0x00, 0xC0, 1, 2, 3}));
  CHECK(std::equal(written.begin() + static_cast<std::ptrdiff_t>(test::d64_offset(18, 0)) + 0x90,
                   written.begin() + static_cast<std::ptrdiff_t>(test::d64_offset(18, 0)) + 0x96,
                   second.begin() + static_cast<std::ptrdiff_t>(test::d64_offset(18, 0)) + 0x90));
}

TEST_CASE("Cbm1541: the jumpers set the device number (local)", "[cbm1541]") {
  const auto rom = rom_1541ii();
  if (rom.empty()) {
    SKIP("the 1541's ROMs are local only (tests/data/local/firmware/c64)");
  }
  Rig rig(rom, 9);
  rig.boot();
  CHECK(test::dos_status(rig.host) == "73,CBM DOS V2.6 1541,00,00");
  test::IecHost<Cbm1541> other(rig.drive, 8, 1);
  CHECK(test::dos_status(other).empty()); // device 8: nobody answers
  CHECK(other.status != 0);
}

TEST_CASE("Cbm1541: a state saved mid-LOAD carries on to the same bytes, and runs are deterministic (local)",
          "[cbm1541]") {
  const auto rom = rom_1541ii();
  if (rom.empty()) {
    SKIP("the 1541's ROMs are local only (tests/data/local/firmware/c64)");
  }
  std::vector<std::uint8_t> file = {0x00, 0x20};
  for (int i = 0; i < 700; ++i) {
    file.push_back(static_cast<std::uint8_t>(i ^ 0x5A));
  }
  // the file made on a first drive's disk
  Rig maker(rom);
  maker.insert(test::make_test_d64());
  maker.boot();
  REQUIRE(test::dos_save(maker.host, "BIG", file));
  maker.host.wait(500'000);
  const auto d64 = devices::to_d64(*maker.disk);

  // two drives the same, to the middle of the LOAD
  Rig a(rom), b(rom);
  a.insert(d64);
  b.insert(d64);
  a.boot();
  b.boot();
  for (Rig* r : {&a, &b}) {
    REQUIRE(test::dos_open(r->host, 0, "BIG"));
    REQUIRE(r->host.talk(0x60));
  }
  std::vector<std::uint8_t> got_a, got_b;
  for (int i = 0; i < 300; ++i) {
    got_a.push_back(a.host.receive().value_or(0));
    got_b.push_back(b.host.receive().value_or(0));
  }
  CHECK(save_state(a.drive) == save_state(b.drive)); // the same steps, the same drive

  // the state into a third drive (the disk as it was), and the bus lines as the host holds them
  const auto state = save_state(a.drive);
  Rig c(rom);
  c.disk = test_disk(d64);
  c.drive.insert(c.disk);
  {
    std::vector<std::byte> blob(state.size());
    std::memcpy(blob.data(), state.data(), state.size());
    auto r = emu::StateArchive::reader(blob);
    c.drive.sync_state(r);
  }
  c.host.atn = a.host.atn;
  c.host.clk = a.host.clk;
  c.host.data = a.host.data;
  CHECK(save_state(c.drive) == state);
  auto got_c = got_a;
  for (Rig* r : {&a, &c}) {
    auto& got = r == &a ? got_a : got_c;
    while ((r->host.status & test::kStatusEoi) == 0 && got.size() < 2000) {
      const auto v = r->host.receive();
      REQUIRE(v.has_value());
      got.push_back(*v);
    }
    r->host.untalk();
  }
  CHECK(got_a == file);
  CHECK(got_c == file);
  CHECK(save_state(a.drive) == save_state(c.drive));
}

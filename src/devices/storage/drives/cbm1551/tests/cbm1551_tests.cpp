// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 1551 as a component, with its own DOS (Commodore's ROM, local only: these SKIP without it), driven through the
// cable's TPI as the Plus/4's KERNAL drives it (its TCBM routines at $EC8B-$EDF9 in 318005-05): the drive found at
// $FEF0 (device 8) or $FEC0 (device 9), the DAV/ACK handshake for each command, data byte and byte read, the status
// on port B. Over it the drive boots, lists a D64 and LOADs, reads each zone's sectors, SAVEs, answers write protect
// and a disk change, and a state saved mid-LOAD carries on to the same bytes.

#include "devices/storage/drives/cbm1551/cbm1551.h"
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
using devices::Cbm1551;
using devices::GcrDisk;

std::vector<std::uint8_t> rom_1551() { return test::read_rom(test::cbm_firmware("c16") / "dos1551-318008-01.bin"); }

// The TCBM codes the KERNAL puts on port A before each exchange.
constexpr std::uint8_t kCommand = 0x81;   // TALK, LISTEN, UNTALK, UNLISTEN
constexpr std::uint8_t kSecondary = 0x82; // the secondary address after TALK or LISTEN
constexpr std::uint8_t kData = 0x83;      // a byte sent
constexpr std::uint8_t kReceive = 0x84;   // a byte asked for

// The computer's side of the cable: the TPI at `base` (port A data, port B the drive's status in bits 0-1, port C
// bit 6 DAV out and bit 7 ACK in), handshaken as the KERNAL does, the drive ticked a microsecond between polls.
class TcbmHost {
public:
  TcbmHost(Cbm1551& drive, std::uint16_t base) : drive_(drive), base_(base) {}

  std::uint8_t status = 0;

  void wait(int us) {
    for (int i = 0; i < us; ++i) {
      drive_.tick();
    }
  }
  // A register of the cable's TPI; nothing if the drive doesn't decode the address.
  std::optional<std::uint8_t> peek(int reg) const {
    std::uint8_t v = 0;
    if (!drive_.host_read(static_cast<std::uint16_t>(base_ + reg), v)) {
      return std::nullopt;
    }
    return v;
  }
  bool poke(int reg, std::uint8_t v) { return drive_.host_write(static_cast<std::uint16_t>(base_ + reg), v); }

  // The KERNAL's set-up of the port at reset ($F313): A out, B in, C bit 6 out (DAV high).
  void init() {
    poke(3, 0xFF);
    poke(4, 0x00);
    poke(0, 0x00);
    poke(5, 0x40);
    poke(2, 0x40);
  }
  // The KERNAL's check for a drive ($EDA9): $55 written to port A reads back, and port B bit 1 is low.
  bool present() {
    if (!poke(0, 0x55)) {
      return false;
    }
    const bool found = peek(0) == 0x55 && (peek(1).value_or(0xFF) & 0x02) == 0;
    poke(0, 0x00);
    return found;
  }

  // One exchange sending a byte ($ECEC): the code, ACK low, the byte with DAV low, ACK high, the status, DAV high.
  bool exchange(std::uint8_t code, std::uint8_t value) {
    poke(0, code);
    if (!until_ack(false)) {
      return false;
    }
    poke(0, value);
    poke(2, 0x00);
    if (!until_ack(true)) {
      return false;
    }
    take_status();
    poke(0, 0x00);
    poke(2, 0x40);
    return true;
  }
  // One byte read ($EC96): the code, ACK low, port A turned round, DAV low, ACK high, the status and the byte, DAV
  // high, ACK low, port A back, DAV low, ACK high, DAV high.
  std::optional<std::uint8_t> receive() {
    poke(0, kReceive);
    if (!until_ack(false)) {
      return std::nullopt;
    }
    poke(3, 0x00);
    poke(2, 0x00);
    if (!until_ack(true)) {
      return std::nullopt;
    }
    const std::uint8_t st = take_status();
    const std::uint8_t value = peek(0).value_or(0xFF);
    poke(2, 0x40);
    if (!until_ack(false)) {
      return std::nullopt;
    }
    poke(3, 0xFF);
    poke(0, 0x00);
    poke(2, 0x00);
    if (!until_ack(true)) {
      return std::nullopt;
    }
    poke(2, 0x40);
    if (st == 1 || st == 2) {
      return std::nullopt; // a timeout: nothing to read (FILE NOT FOUND, a channel not open)
    }
    return value;
  }

  // The primitives the DOS's operations use (tests/support/cbm_drive_host.h).
  bool listen(std::uint8_t secondary) {
    status = 0;
    return present() && exchange(kCommand, 0x20) && exchange(kSecondary, secondary);
  }
  bool talk(std::uint8_t secondary) {
    status = 0;
    return present() && exchange(kCommand, 0x40) && exchange(kSecondary, secondary);
  }
  bool send(std::uint8_t value, bool /*eoi: the 1551 is told by UNLISTEN*/) { return exchange(kData, value); }
  void unlisten() { exchange(kCommand, 0x3F); }
  void untalk() { exchange(kCommand, 0x5F); }

private:
  bool until_ack(bool high) {
    for (int i = 0; i < 3'000'000; ++i) {
      if (((peek(2).value_or(0) & 0x80) != 0) == high) {
        return true;
      }
      wait(1);
    }
    status |= test::kStatusReadTimeout;
    return false;
  }
  // The drive's status on port B: 3 is EOI, else ORed into ST as the KERNAL does.
  std::uint8_t take_status() {
    const auto st = static_cast<std::uint8_t>(peek(1).value_or(0) & 0x03);
    status |= st == 3 ? test::kStatusEoi : st;
    return st;
  }

  Cbm1551& drive_;
  std::uint16_t base_;
};

struct Rig {
  Cbm1551 drive;
  TcbmHost host;
  std::shared_ptr<GcrDisk> disk;

  explicit Rig(std::vector<std::uint8_t> rom, int device = 8)
      : drive(Cbm1551::Config{std::move(rom), device}), host(drive, device == 8 ? 0xFEF0 : 0xFEC0) {
    drive.power_on();
    host.init();
  }
  void insert(const std::vector<std::uint8_t>& d64, bool protect = false) {
    disk = std::make_shared<GcrDisk>(devices::load_gcr_disk(d64));
    disk->write_protected = protect;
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
};

std::vector<std::uint8_t> save_state(Cbm1551& drive) {
  std::vector<std::byte> blob;
  auto w = emu::StateArchive::writer(blob);
  drive.sync_state(w);
  std::vector<std::uint8_t> out(blob.size());
  std::memcpy(out.data(), blob.data(), blob.size());
  return out;
}

void load_state(Cbm1551& drive, const std::vector<std::uint8_t>& state) {
  std::vector<std::byte> blob(state.size());
  std::memcpy(blob.data(), state.data(), state.size());
  auto r = emu::StateArchive::reader(blob);
  drive.sync_state(r);
}

} // namespace

TEST_CASE("Cbm1551: the cable's TPI is found where the KERNAL looks, and the DOS boots (local)", "[cbm1551]") {
  const auto rom = rom_1551();
  if (rom.empty()) {
    SKIP("the 1551's ROM is local only (tests/data/local/firmware/c16)");
  }
  Rig rig(rom);
  rig.boot();
  CHECK(rig.host.present());
  std::uint8_t v = 0;
  CHECK_FALSE(rig.drive.host_read(0xFEC0, v)); // device 9's address: not this drive's
  CHECK(test::dos_status(rig.host) == "73,CBM DOS V2.6 TDISK,00,00");
  CHECK(test::dos_status(rig.host) == "00, OK,00,00");
  CHECK_FALSE(rig.drive.motor());
}

TEST_CASE("Cbm1551: with its jumper set for device 9 it answers at $FEC0 (local)", "[cbm1551]") {
  const auto rom = rom_1551();
  if (rom.empty()) {
    SKIP("the 1551's ROM is local only (tests/data/local/firmware/c16)");
  }
  Rig rig(rom, 9);
  rig.boot();
  std::uint8_t v = 0;
  CHECK_FALSE(rig.drive.host_read(0xFEF0, v));
  CHECK(rig.host.present());
  CHECK(test::dos_status(rig.host).rfind("73,", 0) == 0);
}

TEST_CASE("Cbm1551: a D64 lists and a program LOADs over the parallel cable (local)", "[cbm1551]") {
  const auto rom = rom_1551();
  if (rom.empty()) {
    SKIP("the 1551's ROM is local only (tests/data/local/firmware/c16)");
  }
  Rig rig(rom);
  rig.insert(test::make_test_d64());
  rig.boot();
  const auto listing = test::dos_load(rig.host, "$");
  const auto text = test::listing_text(listing);
  INFO(text);
  REQUIRE(listing.size() > 32);
  CHECK(text.find("0  \"VITRINE         \" VT 2A") != std::string::npos);
  CHECK(text.find("1    \"HELLO\"            PRG") != std::string::npos);
  CHECK(text.find("663 BLOCKS FREE.") != std::string::npos);
  CHECK(test::dos_load(rig.host, "HELLO") == test::basic_program());
  CHECK(test::dos_status(rig.host) == "00, OK,00,00");
  CHECK(test::dos_load(rig.host, "NOTHERE").empty());
  CHECK(test::dos_status(rig.host) == "62, FILE NOT FOUND,00,00");
}

TEST_CASE("Cbm1551: the head steps to the right track and reads the sector asked for, in every zone (local)",
          "[cbm1551]") {
  const auto rom = rom_1551();
  if (rom.empty()) {
    SKIP("the 1551's ROM is local only (tests/data/local/firmware/c16)");
  }
  Rig rig(rom);
  const auto d64 = test::make_test_d64();
  rig.insert(d64);
  rig.boot();
  for (const auto& [track, sector] : {std::pair{1, 20}, {20, 18}, {27, 5}, {35, 16}, {18, 1}}) {
    INFO("track " << track << " sector " << sector);
    const auto block = test::dos_block_read(rig.host, track, sector);
    CHECK(test::dos_status(rig.host) == "00, OK,00,00");
    REQUIRE(block.size() == 256);
    CHECK(std::equal(block.begin(), block.end(), d64.data() + test::d64_offset(track, sector)));
    CHECK(rig.drive.half_track() == (track - 1) * 2);
  }
}

TEST_CASE("Cbm1551: a SAVE writes the file back onto the disk (local)", "[cbm1551]") {
  const auto rom = rom_1551();
  if (rom.empty()) {
    SKIP("the 1551's ROM is local only (tests/data/local/firmware/c16)");
  }
  Rig rig(rom);
  rig.insert(test::make_test_d64());
  rig.boot();
  std::vector<std::uint8_t> file = {0x01, 0x10};
  for (int i = 0; i < 600; ++i) {
    file.push_back(static_cast<std::uint8_t>(i * 3 + 1));
  }
  REQUIRE(test::dos_save(rig.host, "NEW", file));
  rig.host.wait(500'000);
  CHECK(test::dos_status(rig.host) == "00, OK,00,00");
  CHECK(rig.disk->dirty);
  const auto written = devices::to_d64(*rig.disk);
  CHECK(test::d64_file(written, "NEW") == std::optional(file));
  CHECK(test::dos_load(rig.host, "NEW") == file);
}

TEST_CASE("Cbm1551: a write-protected disk refuses a SAVE (local)", "[cbm1551]") {
  const auto rom = rom_1551();
  if (rom.empty()) {
    SKIP("the 1551's ROM is local only (tests/data/local/firmware/c16)");
  }
  Rig rig(rom);
  const auto d64 = test::make_test_d64();
  rig.insert(d64, true);
  rig.boot();
  CHECK((rig.drive.peek(0x0001) & 0x10) == 0); // the 6510T's port bit 4: write protect
  test::dos_save(rig.host, "NEW", {0x01, 0x10, 1, 2, 3});
  CHECK(test::dos_status(rig.host).rfind("26, WRITE PROTECT ON", 0) == 0);
  CHECK_FALSE(rig.disk->dirty);
  CHECK(devices::to_d64(*rig.disk) == d64);
}

TEST_CASE("Cbm1551: another disk with the same ID put in is seen as a new disk (local)", "[cbm1551]") {
  const auto rom = rom_1551();
  if (rom.empty()) {
    SKIP("the 1551's ROM is local only (tests/data/local/firmware/c16)");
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

TEST_CASE("Cbm1551: a state saved mid-LOAD carries on to the same bytes, deterministically (local)", "[cbm1551]") {
  const auto rom = rom_1551();
  if (rom.empty()) {
    SKIP("the 1551's ROM is local only (tests/data/local/firmware/c16)");
  }
  const auto d64 = test::make_test_d64();
  Rig a(rom), b(rom);
  for (Rig* r : {&a, &b}) {
    r->insert(d64);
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
  c.insert(d64);
  load_state(c.drive, state);
  CHECK(save_state(c.drive) == state);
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

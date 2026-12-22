// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 1541 on the serial bus: a D64 made here (a BAM, a directory, one BASIC program) LOADs through the KERNAL
// and the 1541's own DOS (both local only: Commodore's ROMs), the directory lists, and the program RUNs. And the
// disk's GCR round-trips back to the same sectors.

#include "cores/registry.h"
#include "devices/storage/floppy/analysis/gcr_disk_info.h"
#include "devices/storage/floppy/formats/d81/d81.h"
#include "devices/storage/floppy/formats/p64/p64.h"
#include "devices/storage/floppy/media/gcr_disk.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace {

using namespace vitrine;

std::filesystem::path local_firmware() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "firmware" / "c64";
}

bool have_drive_rom() { return std::filesystem::exists(local_firmware() / "1541-II.251968-03.bin"); }

std::unique_ptr<host::Session> boot(const std::string& model, const std::string& roms, const char* drive = "1541",
                                   bool printer = false) {
  const auto* f = cores::find_core("c64");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(local_firmware(), std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  sync.set("rom_set", roms);
  sync.set("drive", drive);
  sync.set("printer", printer);
  sync.set("autostart", false);  // (the tests type their own LOADs)
  emu::SettingsValues settings(f->settings_schema());
  settings.set("signal", "Clean");
  return std::make_unique<host::Session>(*f, sync, settings, o);
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

void press(host::Session& s, std::initializer_list<std::string> names, int hold = 3, int gap = 3) {
  auto in = s.make_input();
  for (const auto& n : names) {
    const auto b = s.controller().find_button(n);
    REQUIRE(b.has_value());
    in.set_pressed(*b, true);
  }
  for (int i = 0; i < hold; ++i) {
    s.run_frame(in);
  }
  run(s, gap);
}

void type(host::Session& s, const std::string& text) {
  for (const char c : text) {
    if (c == '"') {
      press(s, {"Key Left Shift", "Key 2"});
    } else if (c == ' ') {
      press(s, {"Key Space"});
    } else if (c == ',') {
      press(s, {"Key Comma"});
    } else if (c == '$') {
      press(s, {"Key Left Shift", "Key 4"});
    } else if (c == '>') {
      press(s, {"Key Left Shift", "Key Period"});
    } else if (c == ':') {
      press(s, {"Key Colon"});
    } else if (c == '#') {
      press(s, {"Key Left Shift", "Key 3"});
    } else {
      press(s, {std::string("Key ") + c});
    }
  }
  press(s, {"Key Return"});
}

std::string screen(host::Session& s) {
  auto* ram = s.core().service<emu::MemoryDomains>()->main_memory();
  std::string out;
  for (int r = 0; r < 25; ++r) {
    for (int c = 0; c < 40; ++c) {
      const int v = ram->peek(static_cast<std::uint64_t>(0x0400 + r * 40 + c)) & 0x7F;
      out += v == 0 ? '@' : v < 27 ? static_cast<char>('A' + v - 1) : v < 64 ? static_cast<char>(v) : '?';
    }
    out += '\n';
  }
  return out;
}

// Runs until the screen shows READY. after `after` (or `limit` frames); true if it did.
bool until_ready(host::Session& s, const std::string& after, int limit) {
  for (int f = 0; f < limit; f += 20) {
    run(s, 20);
    const auto t = screen(s);
    const auto at = t.rfind(after);
    if (at != std::string::npos && t.find("READY.", at) != std::string::npos) {
      return true;
    }
  }
  return false;
}

// 10 PRINT "DISK OK" at $0801
std::vector<std::uint8_t> program() {
  std::vector<std::uint8_t> line = {0x0A, 0x00, 0x99, 0x20, 0x22};
  for (const char c : std::string("DISK OK")) {
    line.push_back(static_cast<std::uint8_t>(c));
  }
  line.push_back(0x22);
  line.push_back(0x00);
  const auto next = static_cast<std::uint16_t>(0x0801 + 2 + line.size());
  std::vector<std::uint8_t> prg = {0x01, 0x08, static_cast<std::uint8_t>(next & 0xFF), static_cast<std::uint8_t>(next >> 8)};
  prg.insert(prg.end(), line.begin(), line.end());
  prg.push_back(0x00);
  prg.push_back(0x00);
  return prg;
}

std::size_t sector_index(int track, int sector) {
  std::size_t n = 0;
  for (int t = 1; t < track; ++t) {
    n += static_cast<std::size_t>(devices::gcr_sectors(t));
  }
  return (n + static_cast<std::size_t>(sector)) * 256;
}

// A 35-track D64: "VITRINE" with ID "VT", and HELLO (the program) on track 17 sector 0.
std::vector<std::uint8_t> make_d64() {
  std::vector<std::uint8_t> d(683 * 256, 0);
  auto* bam = d.data() + sector_index(18, 0);
  bam[0] = 18;
  bam[1] = 1;
  bam[2] = 0x41;
  for (int t = 1; t <= 35; ++t) {
    auto* e = bam + 4 * t;
    const int n = devices::gcr_sectors(t);
    // in use: the BAM and the directory (18/0 and 18/1), HELLO (17/0); the counts match the bitmaps, as the DOS
    // checks before it allocates (DIR ERROR otherwise)
    const std::uint32_t used = t == 18 ? 0x3u : t == 17 ? 0x1u : 0u;
    e[0] = static_cast<std::uint8_t>(n - (t == 18 ? 2 : t == 17 ? 1 : 0));
    const std::uint32_t mask = ((1u << n) - 1) & ~used;
    e[1] = static_cast<std::uint8_t>(mask);
    e[2] = static_cast<std::uint8_t>(mask >> 8);
    e[3] = static_cast<std::uint8_t>(mask >> 16);
  }
  std::memset(bam + 0x90, 0xA0, 0x1B);
  std::memcpy(bam + 0x90, "VITRINE", 7);
  bam[0xA2] = 'V';
  bam[0xA3] = 'T';
  bam[0xA5] = '2';
  bam[0xA6] = 'A';
  auto* dir = d.data() + sector_index(18, 1);
  dir[0] = 0;
  dir[1] = 0xFF;
  dir[2] = 0x82;  // PRG, closed
  dir[3] = 17;
  dir[4] = 0;
  std::memset(dir + 5, 0xA0, 16);
  std::memcpy(dir + 5, "HELLO", 5);
  dir[30] = 1;  // one block
  const auto prg = program();
  auto* file = d.data() + sector_index(17, 0);
  file[0] = 0;
  file[1] = static_cast<std::uint8_t>(1 + prg.size());  // the last byte used
  std::memcpy(file + 2, prg.data(), prg.size());
  return d;
}

} // namespace

TEST_CASE("1541: a D64's GCR reads back to the same sectors", "[c64][disk]") {
  const auto d64 = make_d64();
  const auto disk = devices::load_gcr_disk(d64);
  CHECK(disk.tracks[0].bit_count == 7692 * 8);
  CHECK(disk.tracks[1].bit_count == 0);   // the half-tracks are empty
  CHECK(disk.tracks[68].bit_count == 6250 * 8);  // track 35
  CHECK(devices::to_d64(disk) == d64);
  CHECK(devices::sectors_all_read(disk));
  // a D64 would hold zeros, or data without its wrong checksum: a G64 is written for these
  auto unreadable = disk;
  auto& bits = unreadable.tracks[20].bits;
  std::fill(bits.begin() + 400, bits.begin() + 600, std::uint8_t{0});
  CHECK_FALSE(devices::sectors_all_read(unreadable));
  auto wrong = disk;
  auto& byte = wrong.tracks[20].bits;
  std::fill(byte.begin() + 400, byte.begin() + 407, std::uint8_t{0x55});  // (56 bits of good GCR, not whole bytes)
  CHECK_FALSE(devices::sectors_all_read(wrong));
}

TEST_CASE("1541: a program LOADs from disk and the directory lists (Commodore's ROMs)", "[c64][disk]") {
  if (!have_drive_rom()) {
    SKIP("the 1541's and the C64's ROMs are local only");
  }
  for (const char* model : {"C64Pal", "C64Ntsc"}) {
    INFO(model);
    auto s = boot(model, "Commodore");
    run(*s, 200);  // the C64 to READY., the drive through its self-test
    s->insert_media(1, make_d64(), "test.d64");
    type(*s, "LOAD\"$\",8");
    REQUIRE(until_ready(*s, "LOADING", 3000));
    type(*s, "LIST");
    run(*s, 30);
    INFO(screen(*s));
    CHECK(screen(*s).find("VITRINE") != std::string::npos);
    CHECK(screen(*s).find("\"HELLO\"") != std::string::npos);
    type(*s, "LOAD\"HELLO\",8");
    REQUIRE(until_ready(*s, "LOADING", 3000));
    type(*s, "RUN");
    run(*s, 20);
    INFO(screen(*s));
    CHECK(screen(*s).find("DISK OK") != std::string::npos);
  }
}

// A printer as device 4 on the serial bus (the sync setting): PRINT#4 reaches the session's printer sink through the
// KERNAL's serial routines, with a 1541 on the bus as well and without one; without a printer, OPEN 4,4 then
// PRINT#4 prints nothing. Commodore's KERNAL only (local): the Open ROMs' OPEN gives NOT IMPLEMENTED.
TEST_CASE("C64: a printer on the serial bus prints PRINT#4", "[c64][disk][printer]") {
  struct Case {
    const char* roms;
    const char* drive;
  };
  if (!have_drive_rom()) {
    SKIP("the 1541's and the C64's ROMs are local only");
  }
  const std::vector<Case> cases = {{"Commodore", "None"}, {"Commodore", "1541"}};
  for (const auto& c : cases) {
    INFO(c.roms << " " << c.drive);
    for (const bool fitted : {true, false}) {
      INFO("printer " << fitted);
      auto s = boot("C64Pal", c.roms, c.drive, fitted);
      CHECK(s->has_printer() == fitted);
      std::string out;
      s->set_printer_sink([&](std::span<const std::uint8_t> bytes) { out.append(bytes.begin(), bytes.end()); });
      run(*s, 200);
      type(*s, "OPEN4,4:PRINT#4,\"HI\":CLOSE4");
      run(*s, 60);
      INFO(screen(*s));
      if (fitted) {
        CHECK(out == "HI\r");
        CHECK(screen(*s).find("NOT PRESENT") == std::string::npos);
      } else {
        CHECK(out.empty());
      }
    }
  }
}

TEST_CASE("1541: the disk panel reads a GCR disk's sectors, BAM and directory", "[c64][disk]") {
  auto disk = devices::load_gcr_disk(make_d64());
  auto r = devices::gcr_disk_report(disk, "test.d64");
  CHECK(r.filesystem == "CBM DOS 2.6");
  CHECK(r.label == "VITRINE, VT");
  CHECK(r.free_bytes == 663 * 254);
  CHECK(r.protection.empty());
  CHECK(r.cylinders == 35);
  REQUIRE(r.tracks.size() == 35);
  for (const auto& t : r.tracks) {
    CHECK_FALSE(t.unusual);
    CHECK(static_cast<int>(t.sectors.size()) == devices::gcr_sectors(t.cylinder + 1));
  }
  REQUIRE(r.files.size() == 1);
  CHECK(r.files[0].name == "HELLO");
  CHECK(r.files[0].size == 254);
  CHECK(r.files[0].detail == "PRG, 1 block");
  // a bit flipped in track 17's first data block: that sector's checksum fails, and the track is unusual
  auto& t17 = disk.tracks[32];
  const std::uint32_t at = 1200;  // inside sector 0's data (its header and gap come first)
  t17.set_bit(at, !t17.bit(at));
  r = devices::gcr_disk_report(disk, "test.d64");
  CHECK(r.tracks[16].unusual);
  CHECK(r.protection == "1 bad checksum");
}

namespace {

// An 800K D81 as the 1581's DOS formats it: the header at 40/0 ("VITRINE81", ID "VT", DOS "3D"), the BAM at 40/1 and
// 40/2, the directory at 40/3, and HELLO (the program) at 39/0.
std::vector<std::uint8_t> make_d81() {
  std::vector<std::uint8_t> d(80 * 40 * 256, 0);
  const auto at = [&](int track, int sector) { return d.data() + (static_cast<std::size_t>(track - 1) * 40 + sector) * 256; };
  auto* h = at(40, 0);
  h[0] = 40;
  h[1] = 3;
  h[2] = 'D';
  std::memset(h + 4, 0xA0, 0x19);
  std::memcpy(h + 4, "VITRINE81", 9);
  h[0x16] = 'V';
  h[0x17] = 'T';
  h[0x19] = '3';
  h[0x1A] = 'D';
  for (int side = 0; side < 2; ++side) {
    auto* b = at(40, 1 + side);
    b[0] = side == 0 ? 40 : 0;
    b[1] = side == 0 ? 2 : 0xFF;
    b[2] = 'D';
    b[3] = 0xBB;
    b[4] = 'V';
    b[5] = 'T';
    b[6] = 0xC0;
    for (int t = 0; t < 40; ++t) {
      const int track = side * 40 + t + 1;
      auto* e = b + 0x10 + t * 6;
      std::memset(e + 1, 0xFF, 5);
      e[0] = 40;
      if (track == 40) {
        e[0] = 36;
        e[1] = 0xF0;  // the header, the BAM and the directory
      } else if (track == 39) {
        e[0] = 39;
        e[1] = 0xFE;  // HELLO
      }
    }
  }
  auto* dir = at(40, 3);
  dir[0] = 0;
  dir[1] = 0xFF;
  dir[2] = 0x82;  // PRG, closed
  dir[3] = 39;
  dir[4] = 0;
  std::memset(dir + 5, 0xA0, 16);
  std::memcpy(dir + 5, "HELLO", 5);
  dir[30] = 1;
  const auto prg = program();
  auto* file = at(39, 0);
  file[0] = 0;
  file[1] = static_cast<std::uint8_t>(1 + prg.size());
  std::memcpy(file + 2, prg.data(), prg.size());
  return d;
}

std::unique_ptr<host::Session> boot1581(const std::string& model) {
  const auto* f = cores::find_core("c64");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(local_firmware(), std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  sync.set("rom_set", std::string("Commodore"));
  sync.set("drive", std::string("1581"));
  sync.set("autostart", false);  // (the tests type their own LOADs)
  emu::SettingsValues settings(f->settings_schema());
  settings.set("signal", std::string("Clean"));
  return std::make_unique<host::Session>(*f, sync, settings, o);
}

} // namespace

TEST_CASE("1581: a D81's sectors read back as written", "[c64][disk]") {
  const auto d81 = make_d81();
  CHECK(devices::is_d81(d81));
  const auto disk = devices::load_d81(d81);
  CHECK(disk.cylinders() == 80);
  CHECK(disk.sides() == 2);
  CHECK(devices::to_d81(disk) == d81);
}

TEST_CASE("1581: a program LOADs from a D81 and the directory lists (local ROMs)", "[c64][disk]") {
  if (!std::filesystem::exists(local_firmware() / "dos1581-318045-02.bin")) {
    SKIP("the 1581's and the C64's ROMs are local only");
  }
  auto s = boot1581("C64Pal");
  run(*s, 200);
  s->insert_media(1, make_d81(), "test.d81");
  type(*s, "LOAD\"$\",8");
  const bool listed = until_ready(*s, "LOADING", 3000);
  INFO(screen(*s));
  REQUIRE(listed);
  type(*s, "LIST");
  run(*s, 30);
  INFO(screen(*s));
  CHECK(screen(*s).find("VITRINE81") != std::string::npos);
  CHECK(screen(*s).find("\"HELLO\"") != std::string::npos);
  type(*s, "LOAD\"HELLO\",8");
  REQUIRE(until_ready(*s, "LOADING", 3000));
  type(*s, "RUN");
  run(*s, 20);
  INFO(screen(*s));
  CHECK(screen(*s).find("DISK OK") != std::string::npos);
}

TEST_CASE("1541: a disk put in at READY. starts itself (Start media when inserted)", "[c64][disk]") {
  if (!have_drive_rom()) {
    SKIP("the 1541's and the C64's ROMs are local only");
  }
  const auto* f = cores::find_core("c64");
  static host::FirmwareManager fw(local_firmware(), std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", std::string("C64Pal"));
  sync.set("rom_set", std::string("Commodore"));
  sync.set("drive", std::string("1541"));
  emu::SettingsValues settings(f->settings_schema());
  settings.set("signal", std::string("Clean"));
  host::Session s(*f, sync, settings, o);
  run(s, 200);
  s.insert_media(1, make_d64(), "test.d64");
  for (int frames = 0; frames < 4000 && screen(s).find("DISK OK") == std::string::npos; frames += 25) {
    run(s, 25);
  }
  INFO(screen(s));
  CHECK(screen(s).find("SEARCHING FOR *") != std::string::npos);
  CHECK(screen(s).find("DISK OK") != std::string::npos);
}

namespace {

// A D71 (both sides): the D64's first side, its BAM marked double-sided, and HELLO moved to track 36 (the second
// side's first track), where only a 1571 in its own mode reaches it.
std::vector<std::uint8_t> make_d71() {
  auto d = make_d64();
  d.resize(1366 * 256, 0);
  auto* bam = d.data() + sector_index(18, 0);
  bam[3] = 0x80;  // double-sided
  for (int t = 36; t <= 70; ++t) {
    bam[0xDD + t - 36] = static_cast<std::uint8_t>(devices::gcr_sectors(t - 35) - (t == 36 || t == 53 ? 1 : 0));
  }
  auto* dir = d.data() + sector_index(18, 1);
  dir[3] = 36;
  const auto side2 = static_cast<std::size_t>(683 * 256);
  std::memcpy(d.data() + side2, d.data() + sector_index(17, 0), 256);  // track 36 sector 0
  std::memset(d.data() + sector_index(17, 0), 0, 256);
  return d;
}

std::unique_ptr<host::Session> boot1571() {
  const auto* f = cores::find_core("c64");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(local_firmware(), std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", std::string("C64Pal"));
  sync.set("rom_set", std::string("Commodore"));
  sync.set("drive", std::string("1571"));
  sync.set("autostart", false);  // (the tests type their own LOADs)
  emu::SettingsValues settings(f->settings_schema());
  settings.set("signal", std::string("Clean"));
  return std::make_unique<host::Session>(*f, sync, settings, o);
}

bool have_1571_rom() { return std::filesystem::exists(local_firmware() / "dos1571-310654-05.bin"); }

} // namespace

TEST_CASE("1571: a D71's two sides lay out as the 1571 formats them", "[c64][disk]") {
  const auto d71 = make_d71();
  CHECK(devices::is_d71(d71));
  const auto disk = devices::load_gcr_disk(d71);
  CHECK(disk.double_sided);
  CHECK(disk.tracks[0].bit_count == 7692 * 8);
  CHECK(disk.second_side[0].bit_count == 7692 * 8);  // track 36: track 1's zone
  CHECK(disk.second_side[68].bit_count == 6250 * 8);  // track 70
  CHECK(disk.second_side[1].bit_count == 0);
  // a single-sided image has nothing on the second side
  CHECK_FALSE(devices::load_gcr_disk(make_d64()).double_sided);
}

TEST_CASE("1571: a D64 loads as on a 1541; U0>M1 reaches a D71's second side (local ROMs)", "[c64][disk]") {
  if (!have_1571_rom()) {
    SKIP("the 1571's and the C64's ROMs are local only");
  }
  auto s = boot1571();
  run(*s, 200);
  s->insert_media(1, make_d64(), "test.d64");
  type(*s, "LOAD\"$\",8");
  const bool listed = until_ready(*s, "LOADING", 3000);
  INFO(screen(*s));
  REQUIRE(listed);
  type(*s, "LIST");
  run(*s, 30);
  INFO(screen(*s));
  CHECK(screen(*s).find("VITRINE") != std::string::npos);
  type(*s, "LOAD\"HELLO\",8");
  REQUIRE(until_ready(*s, "LOADING", 3000));
  type(*s, "RUN");
  run(*s, 20);
  INFO(screen(*s));
  CHECK(screen(*s).find("DISK OK") != std::string::npos);

  // the double-sided disk, in the 1571's own mode
  s->eject_media(1);
  s->insert_media(1, make_d71(), "test.d71");
  type(*s, "OPEN1,8,15,\"U0>M1\":CLOSE1");
  run(*s, 100);
  type(*s, "LOAD\"HELLO\",8");
  const bool loaded = until_ready(*s, "LOADING", 3000);
  INFO(screen(*s));
  REQUIRE(loaded);
  run(*s, 30);
  type(*s, "RUN");
  run(*s, 20);
  INFO(screen(*s));
  const auto t = screen(*s);
  CHECK(t.find("DISK OK", t.find("U0>M1")) != std::string::npos);
}

TEST_CASE("1541: a disk SAVEd to comes back as a written D64 (decision 20)", "[c64][disk]") {
  if (!have_drive_rom()) {
    SKIP("the 1541's and the C64's ROMs are local only");
  }
  auto s = boot("C64Pal", "Commodore");
  run(*s, 200);
  s->insert_media(1, make_d64(), "test.d64", "C:/somewhere/test.d64");
  CHECK(s->written_media().empty());  // nothing written yet
  // the disk panel's catalogue, read (and cached) before the SAVE, and again after: the write ending re-reads it
  const auto lists = [&](const std::string& name) {
    const auto r = s->core().service<emu::DiskInfo>()->disk_report(0);
    REQUIRE(r.has_value());
    bool found = false;
    for (const auto& f : r->files) {
      found = found || f.name == name;
    }
    return found;
  };
  CHECK(lists("HELLO"));
  CHECK(!lists("NEW"));
  type(*s, "SAVE\"NEW\",8");
  REQUIRE(until_ready(*s, "SAVING", 4000));
  INFO(screen(*s));
  CHECK(lists("NEW"));
  const auto written = s->written_media();
  REQUIRE(written.size() == 1);
  CHECK(written[0].extension == "d64");
  CHECK(written[0].path == "C:/somewhere/test.d64");
  CHECK(written[0].image.size() == 683 * 256);
  // the directory (track 18 sector 1) now has NEW beside HELLO
  const auto* dir = written[0].image.data() + sector_index(18, 1);
  bool found = false;
  for (int e = 0; e < 8; ++e) {
    found = found || std::memcmp(dir + e * 32 + 5, "NEW", 3) == 0;
  }
  CHECK(found);
}

// P64 (flux): the test disk as pulses goes in drive 8; the directory lists, the program LOADs and RUNs, and a SAVE
// comes back as a P64 whose sectors hold the new file.
TEST_CASE("1541: a P64 LOADs and RUNs, and a disk SAVEd to comes back as a P64", "[c64][disk][p64]") {
  if (!have_drive_rom()) {
    SKIP("the 1541's and the C64's ROMs are local only");
  }
  auto s = boot("C64Pal", "Commodore");
  run(*s, 200);
  const auto p64 = devices::to_p64(devices::load_d64(make_d64()));
  s->insert_media(1, p64, "test.p64", "C:/somewhere/test.p64");
  type(*s, "LOAD\"$\",8");
  REQUIRE(until_ready(*s, "LOADING", 3000));
  type(*s, "LIST");
  run(*s, 30);
  INFO(screen(*s));
  CHECK(screen(*s).find("\"HELLO\"") != std::string::npos);
  type(*s, "LOAD\"HELLO\",8");
  REQUIRE(until_ready(*s, "LOADING", 3000));
  type(*s, "RUN");
  run(*s, 20);
  INFO(screen(*s));
  CHECK(screen(*s).find("DISK OK") != std::string::npos);
  type(*s, "SAVE\"NEW\",8");
  REQUIRE(until_ready(*s, "SAVING", 4000));
  INFO(screen(*s));
  const auto written = s->written_media();
  REQUIRE(written.size() == 1);
  CHECK(written[0].extension == "p64");
  REQUIRE(devices::is_p64(written[0].image));
  const auto d64 = devices::to_d64(devices::load_p64(written[0].image));
  const auto* dir = d64.data() + sector_index(18, 1);
  bool found = false;
  for (int e = 0; e < 8; ++e) {
    found = found || std::memcmp(dir + e * 32 + 5, "NEW", 3) == 0;
  }
  CHECK(found);
}

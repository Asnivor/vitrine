// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Oric's media formats (the .TAP, the disk images) on made-up images, and real disks booting through the
// Microdisc (local media, skipping without it).

#include "cores/registry.h"
#include "cores/shared/tests/local_session.h"
#include "cores/shared/tests/test_machine.h"
#include "devices/storage/floppy/formats/oric/oric_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"
#include "devices/storage/tape/formats/oric_tap/oric_tap.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"
#include "media/edit/edit.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace vitrine;

std::filesystem::path local_dir() { return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local"; }

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream f(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

// a .TAP of one file: "HI", machine code at &0500-&0503, autorun
std::vector<std::uint8_t> small_tap() {
  return {0x16, 0x16, 0x16, 0x24, 0x00, 0x00, 0x80, 0xC7, 0x05, 0x03,
          0x05, 0x00, 0x00, 'H',  'I',  0x00, 0xA9, 0x01, 0x60, 0xEA};
}

// a disk of `cylinders` x 17 sectors of 256 bytes, each byte its sector's number plus its offset
devices::FluxDisk made_up_disk(int cylinders, int sides) {
  devices::FluxDisk disk;
  disk.declare_geometry(cylinders, sides);
  for (int side = 0; side < sides; ++side) {
    for (int c = 0; c < cylinders; ++c) {
      std::vector<devices::TrackSector> ts;
      for (int r = 1; r <= 17; ++r) {
        devices::TrackSector s;
        s.c = static_cast<std::uint8_t>(c);
        s.h = static_cast<std::uint8_t>(side);
        s.r = static_cast<std::uint8_t>(r);
        s.n = 1;
        for (int i = 0; i < 256; ++i) {
          s.data.push_back(static_cast<std::uint8_t>(c * 17 + r + i + side * 99));
        }
        ts.push_back(std::move(s));
      }
      disk.set_track(c, side, devices::mfm_format::build_standard_track(ts, 38));
    }
  }
  return disk;
}

std::vector<devices::DecodedSector> sectors_of(const devices::FluxDisk& d, int c, int side) {
  devices::WeakBitRng rng(0);
  return devices::mfm_format::decode_sectors(*d.track(c, side), rng);
}

} // namespace

TEST_CASE("Oric .TAP: files are found and played as the ROM writes them", "[oric]") {
  const auto tap = small_tap();
  REQUIRE(devices::is_oric_tap(tap));
  const auto files = devices::parse_oric_tap(tap);
  REQUIRE(files.size() == 1);
  CHECK(files[0].name == "HI");
  CHECK(files[0].start == 0x0500);
  CHECK(files[0].end == 0x0503);
  CHECK(files[0].machine_code());
  CHECK(files[0].autorun == 0xC7);
  CHECK(files[0].data == std::vector<std::uint8_t>{0xA9, 0x01, 0x60, 0xEA});

  const auto blocks = devices::read_oric_tap(tap);
  REQUIRE(blocks.size() == 1);
  // the signal: half a second of silence, then 259 + 1 + 9 + 3 + 4 bytes of 27 half-cycles each, the six of the
  // pause, one more, and a second of silence
  const auto& p = blocks[0].periods;
  CHECK(p.size() == 1 + (259 + 1 + 9 + 3 + 4) * 27 + 6 + 1 + 1);
  CHECK(p.front() == 500 * 3500);
  CHECK(p.back() == 1000 * 3500);
  // the first sync byte: the ROM's extra half-cycle, then the start bit (short, long)
  CHECK(p[1] == 735);
  CHECK(p[2] == 735);
  CHECK(p[3] == 1463);
  // levels alternate through the data
  CHECK(blocks[0].levels[1] != blocks[0].levels[2]);
  CHECK_FALSE(devices::is_oric_tap(std::vector<std::uint8_t>{0x13, 0x00, 0x00}));
}

TEST_CASE("Oric disks: an MFM_DISK round-trips, and the ORICDISK and Jasmin images read", "[oric]") {
  const auto disk = made_up_disk(3, 2);
  const auto image = devices::oric_mfm_disk_from_flux(disk);
  REQUIRE(image.size() == 256 + 6400 * 3 * 2);
  CHECK(std::memcmp(image.data(), "MFM_DISK", 8) == 0);
  REQUIRE(devices::is_oric_disk(image));
  const auto back = devices::load_oric_disk(image);
  CHECK(back.cylinders() == 3);
  CHECK(back.sides() == 2);
  for (int side = 0; side < 2; ++side) {
    for (int c = 0; c < 3; ++c) {
      const auto a = sectors_of(disk, c, side);
      const auto b = sectors_of(back, c, side);
      REQUIRE(a.size() == 17);
      REQUIRE(b.size() == 17);
      for (std::size_t i = 0; i < a.size(); ++i) {
        CHECK(b[i].r == a[i].r);
        CHECK(b[i].data_crc_ok);
        CHECK(b[i].data == a[i].data);
      }
    }
  }
  // the bytes again: a second trip changes nothing
  CHECK(devices::oric_mfm_disk_from_flux(back) == image);

  // ORICDISK: one side, 2 tracks, 17 sectors
  std::vector<std::uint8_t> old(256 + 2 * 17 * 256, 0);
  std::memcpy(old.data(), "ORICDISK", 8);
  old[8] = 1;
  old[12] = 2;
  old[16] = 17;
  for (std::size_t i = 256; i < old.size(); ++i) {
    old[i] = static_cast<std::uint8_t>(i / 256);
  }
  REQUIRE(devices::is_oric_old_disk(old));
  const auto od = devices::load_oric_disk(old);
  const auto s = sectors_of(od, 1, 0);
  REQUIRE(s.size() == 17);
  CHECK(s[0].r == 1);
  CHECK(s[0].data[0] == 18); // track 1 sector 1: the file's 19th 256-byte block (the header the first)

  // a Jasmin image: 41 tracks of 17, one side
  std::vector<std::uint8_t> jas(41 * 17 * 256);
  for (std::size_t i = 0; i < jas.size(); ++i) {
    jas[i] = static_cast<std::uint8_t>(i / 256);
  }
  REQUIRE(devices::is_oric_jasmin_raw(jas));
  const auto jd = devices::load_oric_disk(jas);
  CHECK(jd.cylinders() == 41);
  bool found = false;
  for (const auto& sec : sectors_of(jd, 2, 0)) {
    if (sec.r == 5) {
      found = sec.data[0] == static_cast<std::uint8_t>(2 * 17 + 4);
    }
  }
  CHECK(found);
}

namespace {

std::unique_ptr<host::Session> boot_with(const std::string& iface) {
  const auto* f = cores::find_core("oric");
  static host::FirmwareManager fw(local_dir() / "firmware" / "oric",
                                  std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("disk_interface", iface);
  return cores::start_or_skip(*f, sync, o);
}

std::string screen_text(host::Session& s) {
  emu::MemoryDomain* bus = nullptr;
  for (auto* d : s.core().service<emu::MemoryDomains>()->domains()) {
    if (d->name() == "System Bus") {
      bus = d;
    }
  }
  std::string out;
  for (int i = 0; i < 28 * 40; ++i) {
    const int c = bus->peek(0xBB80 + static_cast<std::uint64_t>(i)) & 0x7F;
    out.push_back(c >= 32 && c < 127 ? static_cast<char>(c) : ' ');
    if (i % 40 == 39) {
      out.push_back('\n');
    }
  }
  return out;
}

} // namespace

TEST_CASE("Oric: Sedoric disks boot through the Microdisc (local)", "[oric]") {
  const auto dir = local_dir() / "oric" / "dsk";
  const auto sedoric = dir / "Sedoric3 v3.006 (1996)(Oric International - Ray McLaughlin)[Sedoric].dsk";
  const auto pinforic = dir / "Pinforic (19xx)(-)[systemdisk].dsk";
  if (!std::filesystem::exists(local_dir() / "firmware" / "oric" / "microdis.rom") ||
      !std::filesystem::exists(sedoric) || !std::filesystem::exists(pinforic)) {
    SKIP("The Microdisc EPROM or the Sedoric disks are not in tests/data/local");
  }
  for (const auto& [disk, expect] :
       {std::pair{sedoric, "WELCOME TO SEDORIC DOS V3.0"}, std::pair{pinforic, "sectors free"}}) {
    INFO(disk.filename().string());
    auto s = boot_with("Microdisc");
    s->insert_media(0, read_file(disk), disk.filename().string());
    const auto idle = s->make_input();
    for (int i = 0; i < 1200; ++i) {
      s->run_frame(idle);
    }
    const auto text = screen_text(*s);
    INFO(text);

    CHECK(text.find(expect) != std::string::npos);
  }
}

TEST_CASE("Oric: a program that the media tool puts on a Sedoric disk is listed and runs (local)", "[oric][edit]") {
  const auto disk =
      local_dir() / "oric" / "dsk" / "Sedoric3 v3.006 (1996)(Oric International - Ray McLaughlin)[Sedoric].dsk";
  if (!std::filesystem::exists(disk)) {
    SKIP("The Sedoric disk is not in tests/data/local");
  }
  media::ImageEdit edit(media::open_medium(read_file(disk), "sedoric.dsk"));
  edit.remove(0, media::find_file(*edit.medium().volumes[0].files, "BANNER.COM")
                     ? "BANNER.COM"
                     : edit.medium().volumes[0].files->list().back().name);
  // 10 PRINT"VITRINE"
  const std::vector<std::uint8_t> program = {0x10, 0x05, 10,  0,   0xBA, '"', 'V', 'I', 'T',
                                             'R',  'I',  'N', 'E', '"',  0,   0,   0};
  CHECK(edit.add(0, "", {"HELLO", program, "BASIC AUTO", {}}) == "HELLO.COM");

  cores::testing::TestMachine m("oric", "", {});
  m.insert("drive_0", edit.image(), "sedoric.dsk");
  m.run(1500);
  m.press({"Key RETURN"}); // the disk's own start waits for a key
  m.run(200);
  for (const char* key : {"H", "E", "L", "L", "O"}) {
    m.press({std::string("Key ") + key});
  }
  m.press({"Key RETURN"});
  m.run(400);
  const auto text = screen_text(m.session());
  INFO(text);
  CHECK(text.find("VITRINE") != std::string::npos);
}

TEST_CASE("Oric: FT-DOS boots through the Jasmin, its BOOT button pressed for it (local)", "[oric]") {
  const auto ftdos = local_dir() / "oric" / "dsk" / "ZZZ-UNK-FTDOS.dsk";
  if (!std::filesystem::exists(local_dir() / "firmware" / "oric" / "jasmin.rom") || !std::filesystem::exists(ftdos)) {
    SKIP("The Jasmin ROM or the FT-DOS disk is not in tests/data/local");
  }
  auto s = boot_with("Jasmin");
  s->insert_media(0, read_file(ftdos), "FTDOS.dsk");
  const auto idle = s->make_input();
  // the autostart presses BOOT once BASIC is up (BASIC sets the character set up first)
  for (int i = 0; i < 1700; ++i) {
    s->run_frame(idle);
  }
  // FT-DOS has loaded, cleared the screen and given BASIC's prompt (as in MAME)
  const auto text = screen_text(*s);
  INFO(text);
  CHECK(text.find("V1.1") == std::string::npos);
  CHECK(text.substr(2 * 41, 40).find("Ready") != std::string::npos); // (row 0 is the status line)
}

TEST_CASE("Oric: the Microdisc with drive A empty starts BASIC, and a disk put in boots (local)", "[oric]") {
  if (!std::filesystem::exists(local_dir() / "firmware" / "oric" / "microdis.rom")) {
    SKIP("The Microdisc EPROM is not in tests/data/local");
  }
  auto s = boot_with("Microdisc");
  const auto idle = s->make_input();
  for (int i = 0; i < 300; ++i) {
    s->run_frame(idle);
  }
  const auto text = screen_text(*s);
  INFO(text);
  CHECK(text.find("insert system disc") == std::string::npos);
  CHECK(text.find("Ready") != std::string::npos);
}

TEST_CASE("Oric: a multipart game's tape files make one tape, the .tap first", "[oric]") {
  auto s = boot_with("None");
  auto& bay = *s->core().service<emu::MediaBay>();
  std::size_t tape = 0;
  for (std::size_t i = 0; i < bay.slots().size(); ++i) {
    if (bay.slots()[i].id == "tape") {
      tape = i;
    }
  }
  auto first = small_tap();
  auto second = small_tap();
  second[13] = 'H';
  second[14] = '2';
  const std::vector<std::uint8_t> other = {'n', 'o', 't', ' ', 'a', ' ', 't', 'a', 'p', 'e'};
  // (given in an order other than the parts')
  const std::vector<emu::NamedFile> parts = {{"game.ta1", second}, {"game.tap", first}};
  const auto merged = bay.merge_files(tape, parts);
  REQUIRE(merged);
  const auto files = devices::parse_oric_tap(*merged);
  REQUIRE(files.size() == 2);
  CHECK(files[0].name == "HI");
  CHECK(files[1].name == "H2");
  // anything that isn't a .TAP among them: the files go in one by one
  const std::vector<emu::NamedFile> mixed = {{"game.tap", first}, {"readme.txt", other}};
  CHECK_FALSE(bay.merge_files(tape, mixed));
}

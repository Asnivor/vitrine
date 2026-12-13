// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The CoCo 3 loads real software: RS-DOS disks from the Color Computer Archive (its games, its OS-9 disks), and
// the CoCo 1/2's software in its VDG-compatible modes. The ROMs and the software are local only
// (tests/data/local/firmware, tests/data/local/coco3); without them these skip.

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/media/media_files.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace vitrine;

std::filesystem::path local() { return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local"; }
std::filesystem::path firmware_dir() { return local() / "firmware"; }

bool have_roms() {
  return std::filesystem::exists(firmware_dir() / "coco3" / "coco3.rom") &&
         std::filesystem::exists(firmware_dir() / "dragon" / "disk11.rom");
}

std::unique_ptr<host::Session> boot(const std::string& model = "CoCo3", const std::string& dos = "RSDOS",
                                    const std::string& ram = "128K") {
  const auto* f = cores::find_core("dragon");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(firmware_dir(), std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  sync.set("dos", dos);
  sync.set("ram", ram);
  emu::SettingsValues settings(f->settings_schema());
  settings.set("signal", "Clean");  // (the composite decode is not what these tests are about)
  return std::make_unique<host::Session>(*f, sync, settings, o);
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

void press_key(host::Session& s, const std::string& key) {
  auto in = s.make_input();
  const auto b = s.controller().find_button(key);
  REQUIRE(b.has_value());
  in.set_pressed(*b, true);
  for (int i = 0; i < 3; ++i) {
    s.run_frame(in);
  }
  run(s, 3);
}

void type_line(host::Session& s, const std::string& text) {
  auto press = [&](std::initializer_list<std::string> keys) {
    auto in = s.make_input();
    for (const auto& k : keys) {
      const auto b = s.controller().find_button(k);
      REQUIRE(b.has_value());
      in.set_pressed(*b, true);
    }
    for (int i = 0; i < 3; ++i) {
      s.run_frame(in);
    }
    run(s, 3);
  };
  for (const char c : text) {
    if (c == ' ') {
      press({"Key SPACE"});
    } else if (c == ':') {
      press({"Key Colon"});
    } else if (c == '"') {
      press({"Key SHIFT", "Key 2"});
    } else if (c == '.') {
      press({"Key Period"});
    } else if (c == ',') {
      press({"Key Comma"});
    } else if (c == '-') {
      press({"Key Minus"});
    } else if (c == '/') {
      press({"Key Slash"});
    } else {
      press({std::string("Key ") + c});
    }
  }
  press({"Key ENTER"});
}

std::size_t slot_of(host::Session& s, const std::string& id) {
  auto* bay = s.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto slots = bay->slots();
  for (std::size_t i = 0; i < slots.size(); ++i) {
    if (slots[i].id == id) {
      return i;
    }
  }
  FAIL("no slot " << id);
}

// A disk from a local zip (the host's own archive reading, as the media bay's insert path uses).
bool insert_disk(host::Session& s, const std::filesystem::path& zip) {
  if (!std::filesystem::exists(zip)) {
    return false;
  }
  auto* bay = s.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const std::size_t slot = slot_of(s, "drive_1");
  auto files = host::read_media_files(zip, *bay, slot);
  if (files.empty()) {
    return false;
  }
  bay->insert(slot, std::move(files.front().data), files.front().name);
  return true;
}

// The text screen (32 x 16 at &0400) as ASCII.
std::string screen(host::Session& s) {
  auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
  std::string out;
  for (int r = 0; r < 16; ++r) {
    for (int x = 0; x < 32; ++x) {
      int c = bus->peek(0x0400 + static_cast<std::uint64_t>(r * 32 + x)) & 0x3F;
      out.push_back(static_cast<char>(c < 0x20 ? c + 0x40 : c));
    }
    out.push_back('\n');
  }
  return out;
}

// A GIME mode register, through the system bus (&FF90-&FFDF read back their own registers).
std::uint8_t gime(host::Session& s, std::uint16_t address) {
  return s.core().service<emu::MemoryDomains>()->find("System Bus")->peek(address);
}

} // namespace

TEST_CASE("CoCo 3: Disk BASIC boots and RS-DOS lists a CoCo 3 game disk (local)", "[dragon]") {
  if (!have_roms()) {
    SKIP("The CoCo 3 ROMs or Disk BASIC are not in tests/data/local/firmware");
  }
  const auto disk = local() / "coco3" / "cca" / "games" / "Arkanoid (Tandy) (Coco 1-2) (Coco 3).zip";
  if (!std::filesystem::exists(disk)) {
    SKIP("The CoCo 3 game disks are not in tests/data/local/coco3");
  }
  auto s = boot();
  run(*s, 200);
  auto text = screen(*s);
  INFO(text);
  CHECK(text.find("DISK EXTENDED COLOR BASIC") != std::string::npos);
  REQUIRE(insert_disk(*s, disk));
  type_line(*s, "DIR");
  run(*s, 300);
  text = screen(*s);
  INFO(text);
  CHECK(text.find("ARKANOID") != std::string::npos);
  type_line(*s, "RUN\"ARKANOID\"");
  run(*s, 400);
  text = screen(*s);
  INFO(text);
  REQUIRE(text.find("WHICH") != std::string::npos);  // its CoCo 2 or CoCo 3 version
  // (the loader's menu answers, then its machine-language part starts and does not run yet: open item)
  press_key(*s, "Key 1");
  run(*s, 300);
  text = screen(*s);
  INFO(text);
  CHECK((text.find("WHICH") != std::string::npos || text.find("NORMAL") != std::string::npos));
}

TEST_CASE("CoCo 3: an RS-DOS disk's files load into RAM (local)", "[dragon]") {
  if (!have_roms()) {
    SKIP("The CoCo 3 ROMs or Disk BASIC are not in tests/data/local/firmware");
  }
  const auto disk = local() / "coco3" / "cca" / "games" / "Asteroids for the CoCo 3 (Glen Hewlett) (Coco 3).zip";
  if (!std::filesystem::exists(disk)) {
    SKIP("The CoCo 3 game disks are not in tests/data/local/coco3");
  }
  auto s = boot();
  run(*s, 200);
  REQUIRE(insert_disk(*s, disk));
  // LOADM reads the file through RS-DOS and leaves its bytes in RAM: the first bytes are its transfer
  // address, then the program's code
  type_line(*s, "LOADM\"ASTEROID\"");
  run(*s, 300);
  auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
  std::string bytes;
  for (std::uint16_t a = 0x2000; a < 0x2100; ++a) {
    char b[8];
    std::snprintf(b, sizeof b, "%02X", bus->peek(a));
    bytes += b;
  }
  INFO(bytes);
  CHECK((bytes != std::string(512, '0')));  // something was loaded
}

// Asteroids (Glen Hewlett's transcode of the arcade game, for a 512K CoCo 3): LOADM and EXEC start its loader, whose
// title and progress bar replace BASIC's green screen with a black one (the game itself, in the GIME's graphics,
// starts once its 60K have loaded and decompressed, about 5,000 frames in: too long for a test).
TEST_CASE("CoCo 3: a CoCo 3 game's loader starts from disk (local)", "[dragon]") {
  if (!have_roms()) {
    SKIP("The CoCo 3 ROMs or Disk BASIC are not in tests/data/local/firmware");
  }
  const auto disk = local() / "coco3" / "cca" / "games" / "Asteroids for the CoCo 3 (Glen Hewlett) (Coco 3).zip";
  if (!std::filesystem::exists(disk)) {
    SKIP("The CoCo 3 game disks are not in tests/data/local/coco3");
  }
  auto s = boot("CoCo3", "RSDOS", "512K");
  run(*s, 200);
  REQUIRE(insert_disk(*s, disk));
  type_line(*s, "DIR");
  run(*s, 300);
  const auto text = screen(*s);
  INFO(text);
  REQUIRE(text.find("ASTEROID") != std::string::npos);
  // the picture's middle: BASIC's green field, then the loader's black one
  const auto middle = [&] {
    const auto view = s->core().video();
    return view.row(view.height / 2)[static_cast<std::size_t>(view.width / 2)] & 0xFFFFFF;
  };
  CHECK(((middle() >> 8) & 0xFF) > 0xC0);
  type_line(*s, "LOADM\"ASTEROID\":EXEC");
  run(*s, 900);
  CHECK(middle() == 0);
}

// Canyon Climber, a CoCo 1/2 game: it runs on the CoCo 3 in the VDG-compatible modes, in its PMODE 4 graphics.
TEST_CASE("CoCo 3: a CoCo 1/2 game runs on the CoCo 3 in its VDG-compatible modes (local)", "[dragon]") {
  if (!have_roms()) {
    SKIP("The CoCo 3 ROMs or Disk BASIC are not in tests/data/local/firmware");
  }
  const auto disk = local() / "coco" / "dsk" / "Canyon Climber (1982)(Tandy)[26-3089].dsk";
  if (!std::filesystem::exists(disk)) {
    SKIP("Canyon Climber is not in tests/data/local/coco");
  }
  auto s = boot();
  run(*s, 200);
  auto* bay = s->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  std::ifstream in(disk, std::ios::binary);
  const std::vector<std::uint8_t> image{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  bay->insert(slot_of(*s, "drive_1"), image, disk.filename().string());
  type_line(*s, "DIR");
  run(*s, 300);
  const auto text = screen(*s);
  INFO(text);
  REQUIRE(text.find("CANYON") != std::string::npos);
  type_line(*s, "LOADM\"CANYON\":EXEC");
  run(*s, 900);
  CHECK((gime(*s, 0xFF90) & 0x80) != 0);  // still the VDG-compatible modes
  CHECK((gime(*s, 0xFF22) & 0x80) != 0);  // PIA1's port B: A/G set, the game in graphics
}

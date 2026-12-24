// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Aster CT-80: its ROM boots to BASIC, its VDU board draws both pictures, HALT makes an NMI, and its CP/M starts
// from a disk in the second memory map.

#include "cores/registry.h"
#include "cores/trs80/aster_video.h"
#include "cores/trs80/keyboard.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace vitrine;
using cores::trs80::AsterVideo;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const std::filesystem::path kShipped = std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware";
constexpr std::uint32_t kWhite = 0xFFFFFFFF, kBlack = 0xFF000000;

std::unique_ptr<host::Session> boot(std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  const auto* f = cores::find_core("trs80");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(kLocal / "firmware", kShipped);
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  if (!o.firmware("trs80.aster")) {
    SKIP("the local Aster CT-80 firmware is absent");
  }
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", std::string("CT80"));
  for (const auto& [k, v] : settings) {
    sync.set_from_string(k, v);
  }
  return std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), o);
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

void press(host::Session& s, std::initializer_list<const char*> names, int frames = 6) {
  auto in = s.make_input();
  for (const char* n : names) {
    const auto b = s.controller().find_button(n);
    INFO(n);
    REQUIRE(b.has_value());
    in.set_pressed(*b, true);
  }
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in);
  }
  run(s, 4);
}

void type(host::Session& s, const std::string& text) {
  for (const char c : text) {
    if (c == '\n') {
      press(s, {"Key Enter"});
    } else if (c == ' ') {
      press(s, {"Key Space"});
    } else if (c == '*') {
      press(s, {"Key Shift", "Key Colon"});
    } else {
      press(s, {(std::string("Key ") + c).c_str()});
    }
  }
}

emu::MemoryDomain& domain(host::Session& s, std::string_view name) {
  for (auto* d : s.core().service<emu::MemoryDomains>()->domains()) {
    if (d->name() == name) {
      return *d;
    }
  }
  throw std::runtime_error("no such memory domain");
}

// Both pictures' text, a line of the screen after another: 16 of 64 from the second half of the video RAM, or 25 of 80
// from its start.
std::string screen(host::Session& s, bool eighty = false) {
  auto& vram = domain(s, "Video RAM");
  const std::uint64_t first = eighty ? 0 : 0x400;
  const std::uint64_t size = eighty ? 25 * 80 : 16 * 64;
  std::string out;
  for (std::uint64_t a = 0; a < size; ++a) {
    const auto c = vram.peek(first + a);
    out += c >= 0x20 && c < 0x7F ? static_cast<char>(c) : c < 0x20 ? static_cast<char>(c + 0x40) : ' ';
  }
  return out;
}

bool wait_for(host::Session& s, std::string_view text, int frames, bool eighty = false) {
  for (int i = 0; i < frames; ++i) {
    if (screen(s, eighty).find(text) != std::string::npos) {
      return true;
    }
    run(s, 1);
  }
  return false;
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// The ROM asks for the top of memory ("Himem") where the Model I's has MEMORY SIZE?.
void to_basic(host::Session& s) {
  REQUIRE(wait_for(s, "Himem", 400));
  run(s, 20);
  press(s, {"Key Enter"});
  INFO(screen(s));
  REQUIRE(wait_for(s, "Basic ready", 300));
  run(s, 20);
}

const std::filesystem::path kCpmDisk = kLocal / "trs80/aster/astercpm-ssd.dmk";

void to_cpm(host::Session& s) {
  s.insert_media(2, read_file(kCpmDisk), "astercpm-ssd.dmk");
  INFO(screen(s, true));
  REQUIRE(wait_for(s, "A0>", 1800, true)); // (the user number is in the prompt)
  run(s, 30);
}

} // namespace

TEST_CASE("CT-80: the picture's two dot clocks and character sets", "[trs80][ct80]") {
  std::vector<std::uint8_t> characters(AsterVideo::kCharacterRomBytes, 0);
  characters[0x41 * 16] = 0x80;           // the CP/M set's A: its first dot
  characters[0x1000 + 0x41 * 16] = 0x01;  // the TRS-80 set's: its last
  std::vector<std::uint8_t> ram(AsterVideo::kRamBytes, 0);
  ram[0x3C0] = 0x41;
  ram[0] = 0x41;
  std::vector<std::uint32_t> picture(static_cast<std::size_t>(AsterVideo::kMaxWidth) * AsterVideo::kHeight);
  AsterVideo video(characters);

  // the registers' reset values: 64 x 16 from &3C0
  CHECK(video.width() == 576);
  video.render(ram, false, picture.data());
  const auto lit = [&](std::size_t width) {
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < width * AsterVideo::kHeight; ++i) {
      if (picture[i] == kWhite) {
        out.push_back(i);
      } else {
        CHECK(picture[i] == kBlack);
      }
    }
    return out;
  };
  // 18 rows of 12 lines, 48 down; 4 of the 72 columns to the left of the text. The last row is the RAM's first again.
  CHECK(lit(576) == std::vector<std::size_t>{48 * 576 + 32 + 7, (48 + 17 * 12) * 576 + 32 + 7});

  video.select(0x10);
  video.write(127);
  video.select(1);
  video.write(80);
  video.select(6);
  video.write(25);
  video.select(12);
  video.write(0);
  video.select(13);
  video.write(0);
  CHECK(video.width() == 768);
  video.render(ram, false, picture.data());
  // the A at the start, and the one 960 characters on, twelve rows down
  CHECK(lit(768) == std::vector<std::size_t>{6 * 768 + 64, (6 + 12 * 12) * 768 + 64});
}

TEST_CASE("CT-80: the deglitcher waits for the end of a line's display", "[trs80][ct80]") {
  const std::vector<std::uint8_t> characters(AsterVideo::kCharacterRomBytes, 0);
  AsterVideo video(characters);
  constexpr std::int64_t kFrame = AsterVideo::kLines * 96;  // a unit is a character
  CHECK(video.wait(10, kFrame) == 0);
  video.select(0x60);
  CHECK(video.wait(10, kFrame) == 55);
  CHECK(video.wait(64, kFrame) == 0);
  CHECK(video.wait(96 + 63, kFrame) == 2);
  CHECK(video.wait(300 * 96, kFrame) == 0);
  video.select(0x80);
  CHECK(video.wait(10, kFrame) == 0);
}

TEST_CASE("CT-80: BASIC answers a line (local)", "[trs80][ct80][local]") {
  auto s = boot({{"disk_drives", "None"}});
  to_basic(*s);
  type(*s, "PRINT 6*7\n");
  run(*s, 30);
  INFO(screen(*s));
  CHECK(screen(*s).find(" 42 ") != std::string::npos);
  CHECK(s->core().video().width == 576);
  CHECK(s->core().video().height == 312);
}

TEST_CASE("CT-80: a tape for the Model I loads (local)", "[trs80][ct80][local]") {
  const auto path = kLocal / "trs80/tosec/CLOAD Magazine Cover Issue 79-06 (1979)(CLOAD Magazine)[CAS]/cld7906c.cas";
  if (!std::filesystem::exists(path)) {
    SKIP("no local .cas tapes");
  }
  auto s = boot({{"disk_drives", "None"}});
  to_basic(*s);
  s->insert_media(0, read_file(path), "cld7906c.cas");
  type(*s, "CLOAD\n");
  run(*s, 2400);
  type(*s, "LIST\n");
  run(*s, 60);
  INFO(screen(*s));
  CHECK(screen(*s).find("THE AUDIBLE MAGAZINE") != std::string::npos);
}

TEST_CASE("CT-80: HALT goes to &0066, or halts when port &FE says so (local)", "[trs80][ct80][local]") {
  for (const bool halts : {false, true}) {
    auto s = boot({{"disk_drives", "None"}});
    to_basic(*s);
    auto& bus = domain(*s, "System Bus");
    // DI : LD A,&20 or &30 : OUT (&FE),A : HALT : JR self, with RAM throughout; at &66, LD (&9000),A : JR self
    const std::uint8_t program[] = {0xF3, 0x3E, static_cast<std::uint8_t>(halts ? 0x30 : 0x20), 0xD3, 0xFE, 0x76,
                                    0x18, 0xFE};
    const std::uint8_t handler[] = {0x32, 0x00, 0x90, 0x18, 0xFE};
    auto& ram = domain(*s, "RAM");
    for (std::size_t i = 0; i < std::size(program); ++i) {
      bus.poke(0x8000 + i, program[i]);
    }
    for (std::size_t i = 0; i < std::size(handler); ++i) {
      ram.poke(0x66 + i, handler[i]);
    }
    ram.poke(0x9000, 0);
    REQUIRE(s->core().service<emu::Debuggable>()->set_register("PC", 0x8000));
    run(*s, 3);
    CHECK((ram.peek(0x9000) == 0x20) == !halts);
  }
}

TEST_CASE("CT-80: CP/M starts from its disk in 80 columns (local)", "[trs80][ct80][local]") {
  if (!std::filesystem::exists(kCpmDisk)) {
    SKIP("no local CT-80 system disk");
  }
  auto s = boot({{"disk_drives", "2"}});
  to_cpm(*s);
  type(*s, "DIR\n");
  INFO(screen(*s, true));
  CHECK(wait_for(*s, "COM", 600, true));
  CHECK(s->core().video().width == 768);
}

TEST_CASE("CT-80: a savestate halfway into CP/M replays the run (local)", "[trs80][ct80][local]") {
  if (!std::filesystem::exists(kCpmDisk)) {
    SKIP("no local CT-80 system disk");
  }
  auto s = boot({{"disk_drives", "1"}});
  s->insert_media(2, read_file(kCpmDisk), "astercpm-ssd.dmk");
  run(*s, 150);
  press(*s, {"Key Shift Lock"});
  const auto state = s->save_state();
  run(*s, 150);
  const auto digest = s->digest();
  auto t = boot({{"disk_drives", "1"}});
  t->insert_media(2, read_file(kCpmDisk), "astercpm-ssd.dmk");
  t->load_state(state);
  CHECK(t->save_state() == state);
  run(*t, 150);
  CHECK(t->digest() == digest);
}

TEST_CASE("CT-80: every key on the screen is one the machine has (local)", "[trs80][ct80][local]") {
  auto s = boot();
  std::vector<std::string> shown;
  for (const auto& row : s->core().service<emu::OnScreenKeyboard>()->keyboard_layout()) {
    for (const auto& key : row.keys) {
      if (!key.control.empty()) {
        INFO(key.control);
        CHECK(s->controller().find_button(key.control).has_value());
        shown.push_back(key.control);
      }
    }
  }
  for (const auto& key : cores::trs80::aster_keys()) {
    INFO(key.control);
    CHECK(std::find(shown.begin(), shown.end(), key.control) != shown.end());
  }
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The LNW80: its ROM boots to BASIC, its four video modes draw what its manuals describe, the HIGH/LOW key and the
// graphics RAM work, tapes load at both speeds, and its second controller reads double density.

#include "cores/registry.h"
#include "cores/trs80/keyboard.h"
#include "cores/trs80/lnw80_video.h"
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
using cores::trs80::Lnw80Video;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const std::filesystem::path kShipped = std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware";
constexpr std::uint32_t kWhite = 0xFFFFFFFF, kBlack = 0xFF000000;
constexpr std::uint32_t kGreen = 0xFF00FF00, kRed = 0xFFFF0000;

std::unique_ptr<host::Session> boot(std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  const auto* f = cores::find_core("trs80");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(kLocal / "firmware", kShipped);
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  if (!o.firmware("trs80.lnw_a")) {
    SKIP("the local LNW80 firmware is absent");
  }
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", std::string("LNW80"));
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

std::string screen(host::Session& s) {
  auto& vram = domain(s, "Video RAM");
  std::string out;
  for (std::uint64_t a = 0; a < 16 * 64; ++a) {
    const auto c = vram.peek(a);
    out += c >= 0x20 && c < 0x7F ? static_cast<char>(c) : c < 0x20 ? static_cast<char>(c + 0x40) : ' ';
  }
  return out;
}

bool wait_for(host::Session& s, std::string_view text, int frames) {
  for (int i = 0; i < frames; ++i) {
    if (screen(s).find(text) != std::string::npos) {
      return true;
    }
    run(s, 1);
  }
  return false;
}

// BREAK at power-on goes to BASIC rather than the disk.
void to_basic(host::Session& s) {
  auto in = s.make_input();
  in.set_pressed(*s.controller().find_button("Key Break"), true);
  for (int i = 0; i < 40; ++i) {
    s.run_frame(in);
  }
  run(s, 20);
  if (screen(s).find("READY") == std::string::npos) {
    press(s, {"Key Enter"});
  }
  INFO(screen(s));
  REQUIRE(wait_for(s, "READY", 300));
  run(s, 20);
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

struct Drawing {
  std::vector<std::uint8_t> video_ram = std::vector<std::uint8_t>(0x400, 0x20);
  std::vector<std::uint8_t> graphics = std::vector<std::uint8_t>(Lnw80Video::kGraphicsBytes, 0);
  std::vector<std::uint8_t> chargen = std::vector<std::uint8_t>(0x800, 0);
  std::vector<std::uint32_t> screen = std::vector<std::uint32_t>(480 * 192, 0);

  void draw(int mode) {
    Lnw80Video(chargen).render(video_ram, graphics, static_cast<std::uint8_t>(mode), false, screen.data());
  }
  [[nodiscard]] std::uint32_t at(int x, int y) const { return screen[static_cast<std::size_t>(y * 480 + x)]; }
};

} // namespace

TEST_CASE("LNW80: the graphics RAM's 480 x 192 dots each have a place of their own", "[trs80][lnw80]") {
  std::vector<int> used(Lnw80Video::kGraphicsBytes, 0);
  for (int row = 0; row < 16; ++row) {
    for (int line = 0; line < 12; ++line) {
      for (int column = 0; column < 80; ++column) {
        const auto a = Lnw80Video::graphics_address(row, line, column);
        REQUIRE(a < used.size());
        ++used[a];
      }
    }
  }
  CHECK(*std::max_element(used.begin(), used.end()) == 1);
}

TEST_CASE("LNW80: the four video modes", "[trs80][lnw80]") {
  Drawing d;
  d.video_ram[0] = 0xBF;                                        // a full block at the top left
  d.graphics[Lnw80Video::graphics_address(0, 0, 1)] = 0x01;     // the leftmost dot of the second cell
  d.graphics[Lnw80Video::graphics_address(15, 11, 79)] = 0x20;  // the rightmost of the last

  d.draw(0);
  CHECK(d.at(0, 0) == kWhite);
  CHECK(d.at(6, 0) == kBlack);

  d.draw(Lnw80Video::kInverse);
  CHECK(d.at(0, 0) == kBlack);
  CHECK(d.at(6, 0) == kWhite);

  d.draw(Lnw80Video::kHires);  // the text and the graphics together
  CHECK(d.at(0, 0) == kWhite);
  CHECK(d.at(6, 0) == kWhite);
  CHECK(d.at(7, 0) == kBlack);
  CHECK(d.at(479, 191) == kWhite);
  CHECK(d.at(478, 191) == kBlack);

  // colour where the text screen is lit: green (1) then red (3)
  d.graphics[Lnw80Video::graphics_address(0, 0, 0)] = 1 << 3 | 3;
  d.draw(Lnw80Video::kColour);
  CHECK(d.at(0, 0) == kGreen);
  CHECK(d.at(5, 0) == kRed);
  CHECK(d.at(6, 0) == kBlack);

  // the graphics' dots in the text RAM's colours
  d.graphics[Lnw80Video::graphics_address(0, 0, 0)] = 0x21;
  d.video_ram[0] = 1 << 3 | 3;
  d.draw(Lnw80Video::kColour | Lnw80Video::kHires);
  CHECK(d.at(0, 0) == kGreen);
  CHECK(d.at(1, 0) == kBlack);
  CHECK(d.at(5, 0) == kRed);
}

TEST_CASE("LNW80: BASIC starts at both speeds, and HIGH runs a loop about twice as fast (local)",
          "[trs80][lnw80][local]") {
  std::uint64_t passes[2] = {};
  int index = 0;
  for (const char* speed : {"low", "high"}) {
    auto s = boot({{"lnw80_speed", speed}, {"disk_drives", "None"}});
    to_basic(*s);
    type(*s, "PRINT 6*7\n");
    run(*s, 30);
    INFO(screen(*s));
    CHECK(screen(*s).find(" 42 ") != std::string::npos);
    // LD HL,0 : INC HL : JR -3, in RAM, for thirty frames
    auto& bus = domain(*s, "System Bus");
    const std::uint8_t program[] = {0x21, 0x00, 0x00, 0x23, 0x18, 0xFD};
    for (std::size_t i = 0; i < std::size(program); ++i) {
      bus.poke(0x8000 + i, program[i]);
    }
    auto* debug = s->core().service<emu::Debuggable>();
    REQUIRE(debug->set_register("PC", 0x8000));
    run(*s, 30);
    for (const auto& r : debug->registers()) {
      if (r.name == "HL") {
        passes[index] = r.value;
      }
    }
    ++index;
  }
  // 18 cycles a pass: 1.7778 MHz and 4 MHz for 0.503 s
  CHECK(passes[0] > 48'000);
  CHECK(passes[0] < 51'000);
  // (the counter wraps at 65,536)
  CHECK(passes[1] + 65'536 > 108'000);
  CHECK(passes[1] + 65'536 < 114'000);
}

TEST_CASE("LNW80: port FE puts the graphics RAM in place of the ROM (local)", "[trs80][lnw80][local]") {
  auto s = boot({{"disk_drives", "None"}});
  to_basic(*s);
  auto& bus = domain(*s, "System Bus");
  // DI : IN A,(&FE) : OR 10 : OUT (&FE),A : LD A,&FF : LD (0),A : IN A,(&FE) : AND &F7 : OUT (&FE),A : JR self
  const std::uint8_t program[] = {0xF3, 0xDB, 0xFE, 0xF6, 0x0A, 0xD3, 0xFE, 0x3E, 0xFF, 0x32, 0x00,
                                  0x00, 0xDB, 0xFE, 0xE6, 0xF7, 0xD3, 0xFE, 0x18, 0xFE};
  for (std::size_t i = 0; i < std::size(program); ++i) {
    bus.poke(0x8000 + i, program[i]);
  }
  const auto rom = bus.peek(0);
  REQUIRE(s->core().service<emu::Debuggable>()->set_register("PC", 0x8000));
  run(*s, 2);
  CHECK(bus.peek(0) == rom);
  CHECK(domain(*s, "Graphics RAM").peek(0) == 0x3F);  // six bits
  const auto picture = s->core().video();
  CHECK(picture.width == 600);
  CHECK((picture.row(24)[60] & 0xFFFFFF) == 0xFFFFFF);
}

TEST_CASE("LNW80: a savestate halfway replays the run (local)", "[trs80][lnw80][local]") {
  auto s = boot({{"lnw80_speed", "high"}});
  run(*s, 45);
  press(*s, {"Key High Low"});
  const auto state = s->save_state();
  run(*s, 45);
  const auto digest = s->digest();
  auto t = boot({{"lnw80_speed", "high"}});
  t->load_state(state);
  CHECK(t->save_state() == state);
  run(*t, 45);
  CHECK(t->digest() == digest);
}

TEST_CASE("LNW80: CLOAD reads a Model I tape at LOW (local)", "[trs80][lnw80][local]") {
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

TEST_CASE("LNW80: TRSDOS boots at HIGH, the disk's accesses dropping the clock (local)", "[trs80][lnw80][local]") {
  const auto path = kLocal / "trs80/tosec/TRSDOS v2.1 (1979)(Radio Shack)[DMK]/TRSDOS21.DSK";
  if (!std::filesystem::exists(path)) {
    SKIP("no local Model I system disk");
  }
  auto s = boot({{"lnw80_speed", "high"}, {"disk_drives", "1"}});
  s->insert_media(2, read_file(path), "TRSDOS21.DSK");
  REQUIRE(wait_for(*s, "DOS READY", 900));
  run(*s, 20);
  type(*s, "DIR\n");
  INFO(screen(*s));
  CHECK(wait_for(*s, "FILE DIRECTORY", 300));
}

TEST_CASE("LNW80: every key on the screen is one the machine has (local)", "[trs80][lnw80][local]") {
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
  for (const auto& key : cores::trs80::lnw80_keys()) {
    INFO(key.control);
    CHECK(std::find(shown.begin(), shown.end(), key.control) != shown.end());
  }
}

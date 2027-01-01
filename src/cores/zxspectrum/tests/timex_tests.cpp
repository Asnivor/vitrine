// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Timex's machines: the TC2048, the TC2068 and the TS2068 (docs/zxspectrum.md, "The Timex machines"). Their ROMs are
// local only (tests/data/local/firmware/zxspectrum/timex), so all but the snapshot tests skip without them.

#include "cores/registry.h"
#include "cores/zxspectrum/media/snapshot.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

constexpr std::uint16_t kCode = 0x8000;    // where a test's machine code goes
constexpr std::uint16_t kResults = 0x9000; // and what it found
constexpr int kBootFrames = 200;

const emu::CoreFactory& zx() {
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  return *f;
}

host::FirmwareManager& firmware() {
  static host::FirmwareManager fw(kLocal / "firmware", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  return fw;
}

bool have_firmware() {
  int found = 0;
  for (const auto& requirement : zx().firmware()) {
    if (requirement.id == "zx.romtc2048" || requirement.id == "zx.romts2068home" ||
        requirement.id == "zx.romts2068exrom") {
      found += firmware().resolve(requirement).found() ? 1 : 0;
    }
  }
  return found == 3;
}

bool is_2068(const std::string& model) { return model != "TimexTC2048"; }

emu::SettingsValues sync_for(const std::string& model) {
  emu::SettingsValues sync(zx().sync_schema());
  sync.set("machine", model);
  if (is_2068(model)) {
    sync.set("joystick1", std::string("TimexLEFT"));
    sync.set("joystick2", std::string("TimexRIGHT"));
    sync.set("joystick3", std::string("NULL"));
  }
  return sync;
}

host::SessionOptions options() {
  host::SessionOptions o;
  o.firmware = firmware().provider(zx().firmware());
  return o;
}

std::unique_ptr<host::Session> machine(const std::string& model, bool flash_load = false, bool ulaplus = true) {
  auto sync = sync_for(model);
  sync.set("flash_load", flash_load);
  sync.set("ulaplus", ulaplus);
  return std::make_unique<host::Session>(zx(), sync, emu::SettingsValues(zx().settings_schema()), options());
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

emu::InputFrame holding(host::Session& s, std::initializer_list<const char*> names) {
  auto input = s.make_input();
  for (const auto* name : names) {
    const auto button = s.controller().find_button(name);
    INFO(name);
    REQUIRE(button.has_value());
    input.set_pressed(*button, true);
  }
  return input;
}

void press(host::Session& s, std::initializer_list<const char*> names) {
  const auto input = holding(s, names);
  for (int i = 0; i < 4; ++i) {
    s.run_frame(input);
  }
  run(s, 8);
}

emu::MemoryDomain& bus(host::Session& s) {
  auto* domain = s.core().service<emu::MemoryDomains>()->find("System Bus");
  REQUIRE(domain != nullptr);
  return *domain;
}

// Puts `code` at &8000 and the CPU at its start, from the next instruction outside the ROM's interrupt routine.
void run_code(host::Session& s, const std::vector<std::uint8_t>& code) {
  for (std::size_t i = 0; i < code.size(); ++i) {
    bus(s).poke(kCode + i, code[i]);
  }
  auto* hooks = s.core().service<emu::ExecHooks>();
  auto* debug = s.core().service<emu::Debuggable>();
  bool sent = false;
  hooks->set_exec_hook([&](std::uint64_t pc) {
    if (!sent && (pc < 0x0038 || pc > 0x0052)) {
      debug->set_register("SP", 0xBF00);
      debug->set_register("PC", kCode);
      sent = true;
    }
  });
  run(s, 3);
  hooks->set_exec_hook({});
  CHECK(sent);
}

// The first display file as 24 lines of 32 characters, read with the HOME ROM's font.
std::string screen_text(host::Session& s) {
  const auto* rom = s.core().service<emu::MemoryDomains>()->find("ROM - HOME");
  const auto* ram = s.core().service<emu::MemoryDomains>()->find("RAM - 4000-7FFF (Screens)");
  REQUIRE(rom != nullptr);
  REQUIRE(ram != nullptr);
  std::string out;
  for (int row = 0; row < 24; ++row) {
    std::string line;
    for (int column = 0; column < 32; ++column) {
      char found = '?';
      for (int glyph = 0; glyph < 96 && found == '?'; ++glyph) {
        bool same = true;
        for (int y = 0; y < 8 && same; ++y) {
          const auto address = static_cast<std::uint64_t>(((row & 0x18) << 8) | (y << 8) | ((row & 7) << 5) | column);
          same = rom->peek(static_cast<std::uint64_t>(0x3D00 + glyph * 8 + y)) == ram->peek(address);
        }
        if (same) {
          found = static_cast<char>(' ' + glyph);
        }
      }
      line += found;
    }
    while (!line.empty() && line.back() == ' ') {
      line.pop_back();
    }
    out += line + "\n";
  }
  return out;
}

// A pixel of the picture inside the border, the Timex's 512 across.
std::uint32_t paper_pixel(host::Session& s, int x, int y) {
  const auto view = s.core().video();
  return view.row((view.height - 192) / 2 + y)[(view.width - 512) / 2 + x] & 0x00FFFFFF;
}

std::uint32_t border_pixel(host::Session& s) { return s.core().video().row(4)[4] & 0x00FFFFFF; }

std::size_t colours(host::Session& s) {
  const auto view = s.core().video();
  std::set<std::uint32_t> found;
  for (int y = 0; y < view.height; ++y) {
    const auto row = view.row(y);
    found.insert(row.begin(), row.end());
  }
  return found.size();
}

std::size_t slot(host::Session& s, const std::string& id) {
  const auto slots = s.core().service<emu::MediaBay>()->slots();
  std::size_t index = 0;
  while (index < slots.size() && slots[index].id != id) {
    ++index;
  }
  REQUIRE(index < slots.size());
  return index;
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}

long energy(host::Session& s, int frames) {
  long total = 0;
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
    for (const auto sample : s.core().audio().samples) {
      total += std::abs(static_cast<long>(sample));
    }
  }
  return total;
}

} // namespace

TEST_CASE("Timex: each model starts, and answers a typed line (local)", "[zx][timex][local]") {
  if (!have_firmware()) {
    SKIP("the Timex ROMs are local only (tests/data/local/firmware/zxspectrum/timex)");
  }
  struct Expected {
    const char* model;
    const char* message;
    int height;
    double refresh;
  };
  for (const auto& expected : {Expected{"TimexTC2048", "1982", 288, 50.08}, Expected{"TimexTC2068", "1983", 288, 50.08},
                               Expected{"TimexTS2068", "1983", 240, 60.11}}) {
    INFO(expected.model);
    auto s = machine(expected.model);
    run(*s, kBootFrames);
    INFO(screen_text(*s));
    CHECK(screen_text(*s).find(expected.message) != std::string::npos);
    const auto view = s->core().video();
    CHECK(view.width == 704);
    CHECK(view.height == expected.height);
    const auto rate = s->core().refresh_rate();
    const double hz = static_cast<double>(rate.num) / static_cast<double>(rate.den);
    CHECK(hz > expected.refresh - 0.01);
    CHECK(hz < expected.refresh + 0.01);

    // PRINT 6*7
    for (const auto& keys : {std::initializer_list<const char*>{"Key P"},
                             {"Key 6"},
                             {"Key Symbol Shift", "Key B"},
                             {"Key 7"},
                             {"Key Return"}}) {
      press(*s, keys);
    }
    run(*s, 20);
    INFO(screen_text(*s));
    CHECK(screen_text(*s).starts_with("42\n"));
  }
}

TEST_CASE("Timex: each model is deterministic across savestates (local)", "[zx][timex][determinism][local]") {
  if (!have_firmware()) {
    SKIP("the Timex ROMs are local only");
  }
  for (const char* model : {"TimexTC2048", "TimexTC2068", "TimexTS2068"}) {
    INFO(model);
    const auto report = host::verify_determinism(zx(), sync_for(model), 300, 7, options());
    INFO(report.check << " at frame " << report.frame << ": " << report.detail);
    CHECK(report.passed);
  }
}

// Port &FF bits 0-5: which display file, an attribute for each line of a cell, and 512 pixels in two colours.
TEST_CASE("Timex: the SCLD's display modes (local)", "[zx][timex][local]") {
  if (!have_firmware()) {
    SKIP("the Timex ROMs are local only");
  }
  constexpr std::uint32_t kBlack = 0x000000;
  for (const char* model : {"TimexTC2048", "TimexTC2068", "TimexTS2068"}) {
    INFO(model);
    auto s = machine(model);
    run(*s, kBootFrames);
    const auto mode = [&](std::uint8_t value) {
      // DI : LD A,value : OUT (&FF),A : LD A,1 : OUT (&FE),A : JR $
      run_code(*s, {0xF3, 0x3E, value, 0xD3, 0xFF, 0x3E, 0x01, 0xD3, 0xFE, 0x18, 0xFE});
    };
    // The top left cell: the first file has its left half set, the second its right, and each file's attribute has
    // colours of its own: red on black at &5800, green on black at &7800.
    mode(0);
    for (int y = 0; y < 8; ++y) {
      bus(*s).poke(static_cast<std::uint64_t>(0x4000 + y * 0x100), 0xF0);
      bus(*s).poke(static_cast<std::uint64_t>(0x6000 + y * 0x100), y == 3 ? 0x06 : 0x0F);
    }
    bus(*s).poke(0x5800, 0x02);
    bus(*s).poke(0x7800, 0x04);
    run(*s, 3);
    const auto red = paper_pixel(*s, 0, 0);
    const auto border = border_pixel(*s);
    CHECK((red & 0xFF0000) != 0);
    CHECK((red & 0x00FFFF) == 0);
    CHECK(paper_pixel(*s, 7, 0) == red);
    CHECK(paper_pixel(*s, 8, 0) == kBlack);
    CHECK((border & 0x0000FF) != 0);
    CHECK((border & 0xFFFF00) == 0);

    mode(1); // the second display file
    run(*s, 2);
    const auto green = paper_pixel(*s, 8, 0);
    CHECK((green & 0x00FF00) != 0);
    CHECK((green & 0xFF00FF) == 0);
    CHECK(paper_pixel(*s, 7, 0) == kBlack);

    mode(2); // 8x1: the colours of line 0 are &6000's &0F (white on blue), of line 3 &6300's &06 (yellow on black)
    run(*s, 2);
    const auto white = paper_pixel(*s, 0, 0);
    CHECK((white & 0xFF) == ((white >> 8) & 0xFF));
    CHECK((white & 0xFF) == ((white >> 16) & 0xFF));
    CHECK((white & 0xFF) != 0);
    CHECK(paper_pixel(*s, 8, 0) == border); // (blue)
    const auto yellow = paper_pixel(*s, 0, 3);
    CHECK((yellow & 0xFF0000) != 0);
    CHECK((yellow & 0x00FF00) != 0);
    CHECK((yellow & 0x0000FF) == 0);
    CHECK(paper_pixel(*s, 8, 3) == kBlack);

    mode(0x06 | (2 << 3)); // 512 across: ink 2 (red) on 5 (cyan), a column of each file by turns
    run(*s, 2);
    const auto bright_red = paper_pixel(*s, 0, 0);
    const auto bright_cyan = paper_pixel(*s, 4, 0);
    CHECK(bright_red == 0xFF0000);
    CHECK(bright_cyan == 0x00FFFF);
    CHECK(paper_pixel(*s, 3, 0) == bright_red);
    CHECK(paper_pixel(*s, 11, 0) == bright_cyan); // the second file's &0F: four of paper, then four of ink
    CHECK(paper_pixel(*s, 12, 0) == bright_red);
    CHECK(paper_pixel(*s, 15, 0) == bright_red);
    CHECK(border_pixel(*s) == bright_cyan); // the border is the paper, whatever port &FE says
  }
}

TEST_CASE("Timex: ULAplus colours in the Spectrum, second-screen and hi-colour modes (local)",
          "[zx][timex][ulaplus][local]") {
  if (!have_firmware()) {
    SKIP("the Timex ROMs are local only");
  }
  const std::vector<std::uint8_t> palette = {
      0xF3,                               // DI
      0x01, 0x3B, 0xBF,                   // LD BC,&BF3B
      0x3E, 0x08, 0xED, 0x79,             // LD A,8 : OUT (C),A
      0x06, 0xFF, 0x3E, 0xE0, 0xED, 0x79, // LD B,&FF : LD A,&E0 : OUT (C),A
      0x06, 0xBF, 0x3E, 0x02, 0xED, 0x79, // entry 2
      0x06, 0xFF, 0x3E, 0x1C, 0xED, 0x79, // red 7
      0x06, 0xBF, 0x3E, 0x40, 0xED, 0x79, // mode group
      0x06, 0xFF, 0x3E, 0x01, 0xED, 0x79, // palette on
      0x18, 0xFE,                         // JR $
  };
  const auto mode = [&](host::Session& s, std::uint8_t value) {
    run_code(s, {0xF3, 0x3E, value, 0xD3, 0xFF, 0x3E, 0x00, 0xD3, 0xFE, 0x18, 0xFE});
  };
  for (const char* model : {"TimexTC2048", "TimexTC2068", "TimexTS2068"}) {
    INFO(model);
    auto s = machine(model, false, true);
    run(*s, kBootFrames);
    run_code(*s, palette);

    for (int y = 0; y < 8; ++y) {
      bus(*s).poke(static_cast<std::uint64_t>(0x4000 + y * 0x100), 0xF0);
      bus(*s).poke(static_cast<std::uint64_t>(0x6000 + y * 0x100), y == 0 ? 0x02 : 0x00);
    }
    bus(*s).poke(0x5800, 0x02);
    bus(*s).poke(0x7800, 0x02);

    mode(*s, 0);
    run(*s, 2);
    CHECK(paper_pixel(*s, 0, 0) == 0xFF0000);
    CHECK(paper_pixel(*s, 8, 0) == 0x00FF00);
    CHECK(border_pixel(*s) == 0x00FF00);

    mode(*s, 1);
    run(*s, 2);
    CHECK(paper_pixel(*s, 0, 0) == 0x00FF00);
    CHECK(paper_pixel(*s, 12, 0) == 0xFF0000);
    CHECK(paper_pixel(*s, 8, 0) == 0x00FF00);

    mode(*s, 2);
    run(*s, 2);
    CHECK(paper_pixel(*s, 0, 0) == 0xFF0000);
    CHECK(paper_pixel(*s, 8, 0) == 0x00FF00);
  }

  auto off = machine("TimexTC2048", false, false);
  run(*off, kBootFrames);
  bus(*off).poke(0x4000, 0xF0);
  bus(*off).poke(0x6000, 0x02);
  bus(*off).poke(0x7800, 0x02);
  mode(*off, 1);
  run(*off, 2);
  CHECK(paper_pixel(*off, 12, 0) == 0xD70000);
  CHECK(paper_pixel(*off, 8, 0) == 0x000000);
  mode(*off, 2);
  run(*off, 2);
  CHECK(paper_pixel(*off, 0, 0) == 0xD70000);
  CHECK(paper_pixel(*off, 8, 0) == 0x000000);
}

// Port &FF bit 6 holds the frame interrupt off: the ROM's FRAMES counter stands still.
TEST_CASE("Timex: the frame interrupt's off switch (local)", "[zx][timex][local]") {
  if (!have_firmware()) {
    SKIP("the Timex ROMs are local only");
  }
  constexpr std::uint16_t kFrames = 0x5C78;
  for (const char* model : {"TimexTC2048", "TimexTS2068"}) {
    INFO(model);
    auto s = machine(model);
    run(*s, kBootFrames);
    run_code(*s, {0x3E, 0x40, 0xD3, 0xFF, 0xFB, 0x18, 0xFE}); // LD A,&40 : OUT (&FF),A : EI : JR $
    const auto stopped = bus(*s).peek(kFrames);
    run(*s, 10);
    CHECK(bus(*s).peek(kFrames) == stopped);
    run_code(*s, {0xAF, 0xD3, 0xFF, 0xFB, 0x18, 0xFE}); // XOR A : OUT (&FF),A : EI : JR $
    const auto running = bus(*s).peek(kFrames);
    run(*s, 10);
    CHECK(static_cast<std::uint8_t>(bus(*s).peek(kFrames) - running) == 10);
  }
}

// Ports &F4 and &FF bit 7: each 8K of the CPU's memory from the HOME bank, the DOCK or the EXROM.
TEST_CASE("Timex: the horizontal select register's banks (local)", "[zx][timex][local]") {
  if (!have_firmware()) {
    SKIP("the Timex ROMs are local only");
  }
  auto s = machine("TimexTS2068");
  run(*s, kBootFrames);
  // a cartridge with RAM at &2000 (its contents given), a ROM at &A000 and empty RAM at &C000
  std::vector<std::uint8_t> dck = {0, 0, 3, 0, 0, 0, 2, 1, 0};
  dck.insert(dck.end(), 0x2000, 0x55);
  dck.insert(dck.end(), 0x2000, 0xAA);
  s->insert_media(slot(*s, "cartridge"), dck, "banks.dck");
  run(*s, kBootFrames);
  const auto* home = s->core().service<emu::MemoryDomains>()->find("ROM - HOME");
  const auto* exrom = s->core().service<emu::MemoryDomains>()->find("ROM - EXROM");
  REQUIRE(home != nullptr);
  REQUIRE(exrom != nullptr);
  const auto select = [&](std::uint8_t horizontal, std::uint8_t display) {
    // DI : LD A,display : OUT (&FF),A : LD A,horizontal : OUT (&F4),A : JR $
    run_code(*s, {0xF3, 0x3E, display, 0xD3, 0xFF, 0x3E, horizontal, 0xD3, 0xF4, 0x18, 0xFE});
  };
  select(0x00, 0x00);
  bus(*s).poke(0xA123, 0x11);
  CHECK(bus(*s).peek(0x2123) == home->peek(0x2123));
  CHECK(bus(*s).peek(0xA123) == 0x11);

  select(0x62, 0x00); // the DOCK's chunks 1, 5 and 6
  CHECK(bus(*s).peek(0x0123) == home->peek(0x0123));
  CHECK(bus(*s).peek(0x2123) == 0x55);
  CHECK(bus(*s).peek(0xA123) == 0xAA);
  bus(*s).poke(0x2123, 0x77); // the cartridge's RAM
  bus(*s).poke(0xA123, 0x77); // its ROM
  CHECK(bus(*s).peek(0x2123) == 0x77);
  CHECK(bus(*s).peek(0xA123) == 0xAA);
  const auto state = s->save_state();
  bus(*s).poke(0x2123, 0x78);
  s->load_state(state);
  CHECK(bus(*s).peek(0x2123) == 0x77);

  select(0x01, 0x00); // the DOCK's chunk 0, where the cartridge has nothing
  CHECK(bus(*s).peek(0x0123) == 0xFF);

  select(0x03, 0x80); // the EXROM, its 8K in both chunks
  CHECK(bus(*s).peek(0x00FC) == exrom->peek(0x00FC));
  CHECK(bus(*s).peek(0x20FC) == exrom->peek(0x00FC));
  CHECK(bus(*s).peek(0xA123) == 0x11);
}

// A cartridge that takes the HOME ROM's place (the Spectrum emulators), its header listing the machine's RAM too: the
// program still writes to the RAM that is displayed.
TEST_CASE("Timex: a cartridge can replace the HOME ROM (local)", "[zx][timex][local]") {
  if (!have_firmware()) {
    SKIP("the Timex ROMs are local only");
  }
  auto s = machine("TimexTS2068");
  // DI : LD A,&12 (red on red) : LD (&5800),A : JR $
  std::vector<std::uint8_t> dck = {255, 2, 2, 1, 1, 1, 1, 1, 1, 0xF3, 0x3E, 0x12, 0x32, 0x00, 0x58, 0x18, 0xFE};
  dck.resize(9 + 2 * 0x2000, 0x00);
  s->insert_media(slot(*s, "cartridge"), dck, "home.dck");
  run(*s, 10);
  const auto video = s->core().video();
  int red = 0;
  for (int y = 0; y < video.height; ++y) {
    red += static_cast<int>(std::ranges::count_if(
        video.row(y), [](std::uint32_t pixel) { return (pixel & 0x00FF0000) != 0 && (pixel & 0x0000FFFF) == 0; }));
  }
  CHECK(red > 0);
}

// The 2068s' AY-3-8912 at ports &F5 and &F6, and the joysticks on its port A: A8 the left, A9 the right.
TEST_CASE("Timex: the 2068's AY and joysticks (local)", "[zx][timex][local]") {
  if (!have_firmware()) {
    SKIP("the Timex ROMs are local only");
  }
  auto s = machine("TimexTS2068");
  run(*s, kBootFrames);
  const long quiet = energy(*s, 25);
  std::vector<std::uint8_t> code = {0xF3};
  const std::array<std::array<int, 2>, 4> registers = {{{0, 0x00}, {1, 0x01}, {7, 0x3E}, {8, 0x0F}}};
  for (const auto& [reg, value] : registers) {
    // LD A,reg : OUT (&F5),A : LD A,value : OUT (&F6),A
    for (const int b : {0x3E, reg, 0xD3, 0xF5, 0x3E, value, 0xD3, 0xF6}) {
      code.push_back(static_cast<std::uint8_t>(b));
    }
  }
  // LD A,14 : OUT (&F5),A : loop: LD BC,&01F6 : IN A,(C) : LD (&9000),A : LD B,2 : IN A,(C) : LD (&9001),A : JR loop
  code.insert(code.end(), {0x3E, 0x0E, 0xD3, 0xF5, 0x01, 0xF6, 0x01, 0xED, 0x78, 0x32, 0x00,
                           0x90, 0x06, 0x02, 0xED, 0x78, 0x32, 0x01, 0x90, 0x18, 0xEF});
  run_code(*s, code);
  const long tone = energy(*s, 25);
  INFO("quiet " << quiet << ", tone " << tone);
  CHECK(tone > 1'000'000);
  CHECK(quiet * 20 < tone);

  CHECK(bus(*s).peek(kResults) == 0xFF);
  CHECK(bus(*s).peek(kResults + 1) == 0xFF);
  s->run_frame(holding(*s, {"P1 Up", "P1 Button", "P2 Left"}));
  s->run_frame(holding(*s, {"P1 Up", "P1 Button", "P2 Left"}));
  CHECK(bus(*s).peek(kResults) == 0x7E);     // up is bit 0, the button bit 7
  CHECK(bus(*s).peek(kResults + 1) == 0xFB); // left is bit 2
}

TEST_CASE("Timex: the TC2048's own Kempston port (local)", "[zx][timex][local]") {
  if (!have_firmware()) {
    SKIP("the Timex ROMs are local only");
  }
  auto s = machine("TimexTC2048");
  run(*s, kBootFrames);
  run_code(*s, {0xF3, 0xDB, 0x1F, 0x32, 0x00, 0x90, 0x18, 0xF9}); // DI : loop: IN A,(&1F) : LD (&9000),A : JR loop
  CHECK(bus(*s).peek(kResults) == 0x00);
  s->run_frame(holding(*s, {"P1 Right", "P1 Button"}));
  s->run_frame(holding(*s, {"P1 Right", "P1 Button"}));
  CHECK(bus(*s).peek(kResults) == 0x11);
}

// A .z80 and an .szx carry the machine and its two registers.
TEST_CASE("Timex: snapshots keep the machine and its registers", "[zx][timex][snapshot]") {
  namespace zx = cores::zx;
  zx::Snapshot snap;
  for (const std::size_t bank : {5U, 2U, 0U}) {
    snap.banks[bank] = std::vector<std::uint8_t>(0x4000, static_cast<std::uint8_t>(bank));
  }
  for (const auto timex : {zx::Snapshot::Timex::TC2048, zx::Snapshot::Timex::TC2068, zx::Snapshot::Timex::TS2068,
                           zx::Snapshot::Timex::None}) {
    const bool any = timex != zx::Snapshot::Timex::None;
    snap.timex = timex;
    snap.timex_horizontal_select = any ? 0x42 : 0;
    snap.timex_display_control = any ? 0x3E : 0;
    for (const auto& back : {zx::read_z80(zx::write_z80(snap)), zx::read_szx(zx::write_szx(snap))}) {
      CHECK(back.timex == timex);
      CHECK(back.timex_horizontal_select == snap.timex_horizontal_select);
      CHECK(back.timex_display_control == snap.timex_display_control);
      REQUIRE(back.banks[2].has_value());
      CHECK(back.banks[2]->at(100) == 2);
    }
  }
}

// Timex Command Cartridges: machine code ones that take the HOME ROM's place (LROS), BASIC ones and code above &8000
// (AROS), and one of 64K. Each reaches a picture of its own.
TEST_CASE("Timex: cartridges start (local)", "[zx][timex][cartridge][local]") {
  const auto folder = kLocal / "zxspectrum/dck-games";
  if (!have_firmware() || !std::filesystem::exists(folder)) {
    SKIP("the Timex ROMs and cartridges are local only");
  }
  int run_count = 0;
  for (const char* name :
       {"Gyruss (1984)(Parker)(TC2068-TS2068)", "Hungry Horace (1983)(Timex)(TC2068-TS2068)",
        "Androids (1983)(Timex)(TC2068-TS2068)", "Crazy Bugs! (1983)(Timex)(TC2068-TS2068)",
        "Penetrator (1983)(Timex)(TC2068-TS2068)", "Shadow of the Unicorn (1985)(Mikro-Gen)(TC2068-TS2068)[p]"}) {
    const auto image = read_file(folder / name / (std::string(name) + ".dck"));
    if (image.empty()) {
      continue;
    }
    // The two machines run the same ROMs; the cartridges take turns between them.
    for (const char* model : {run_count % 2 == 0 ? "TimexTC2068" : "TimexTS2068"}) {
      INFO(name << " on the " << model);
      auto s = machine(model);
      s->insert_media(slot(*s, "cartridge"), image, std::string(name) + ".dck");
      run(*s, 400);
      const auto text = screen_text(*s);
      INFO(text);
      CHECK(text.find("Sinclair Research") == std::string::npos);
      CHECK(colours(*s) >= 2); // (Crazy Bugs has its title in two)
      ++run_count;
    }
  }
  CHECK(run_count > 0);
}

// A TS2068 program from tape, by the EXROM's loader: from the signal, and at once with the flash loading setting.
TEST_CASE("Timex: a TS2068 tape loads (local)", "[zx][timex][tape][local]") {
  const std::string name = "Cross Chase (2021-05-13)(Caruso, Fabrizio)";
  const auto image = read_file(kLocal / "zxspectrum/ts2068/Timex Sinclair TS-2068 - Games (TOSEC-v2021-07-25)" / name /
                               (name + ".tap"));
  if (!have_firmware() || image.empty()) {
    SKIP("the Timex ROMs and tapes are local only");
  }
  for (const bool flash : {true, false}) {
    INFO((flash ? "flash loading" : "from the signal"));
    auto s = machine("TimexTS2068", flash);
    s->insert_media(slot(*s, "tape"), image, name + ".tap");
    run(*s, kBootFrames);
    press(*s, {"Key J"}); // LOAD
    press(*s, {"Key Symbol Shift", "Key P"});
    press(*s, {"Key Symbol Shift", "Key P"});
    press(*s, {"Key Return"});
    run(*s, 10);
    s->run_frame(holding(*s, {"Play Tape"}));
    const auto* deck = s->core().service<emu::TapeDeckStatus>();
    const auto last = static_cast<int>(deck->blocks().size()) - 1;
    int frames = 0;
    while (frames < 20'000 && deck->current_block() < last) {
      run(*s, 50);
      frames += 50;
    }
    run(*s, 1500);
    INFO("at the last block after " << frames << " frames");
    INFO(screen_text(*s));
    CHECK(frames < 20'000);
    CHECK(screen_text(*s).find("Tape loading error") == std::string::npos);
    CHECK(colours(*s) >= 2); // (Crazy Bugs has its title in two)
  }
}

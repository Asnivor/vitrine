// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Cartridges, built here: a normal 8K one with the KERNAL's CBM80 autostart signature starts itself; an Ocean
// cartridge switches banks at $DE00 (from code copied to RAM); an Ultimax one runs from its own reset vector with
// only $0000-$0FFF of RAM; and a savestate keeps the bank.

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace vitrine;

std::unique_ptr<host::Session> boot(const std::string& port1 = "Joystick", const std::string& sid2 = "None") {
  const auto* f = cores::find_core("c64");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "firmware" / "c64",
                                  std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", std::string("C64Pal"));
  sync.set("rom_set", std::string("OpenRoms"));
  sync.set("drive", std::string("None"));
  sync.set("port1", port1);
  sync.set("sid2", sid2);
  emu::SettingsValues settings(f->settings_schema());
  settings.set("signal", std::string("Clean"));
  return std::make_unique<host::Session>(*f, sync, settings, o);
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

std::uint8_t peek(host::Session& s, std::uint16_t a) {
  return static_cast<std::uint8_t>(s.core().service<emu::MemoryDomains>()->main_memory()->peek(a));
}

std::size_t cart_slot(host::Session& s) {
  const auto slots = s.core().service<emu::MediaBay>()->slots();
  std::size_t i = 0;
  while (i < slots.size() && slots[i].id != "cartridge") {
    ++i;
  }
  REQUIRE(i < slots.size());
  return i;
}

// A CRT file: its header (type, EXROM and GAME levels) and 8K CHIP packets.
struct ChipSpec {
  std::uint16_t bank, address;
  std::vector<std::uint8_t> data;
};
std::vector<std::uint8_t> crt(std::uint16_t type, bool exrom_low, bool game_low, const std::vector<ChipSpec>& chips) {
  std::vector<std::uint8_t> f(0x40, 0);
  std::memcpy(f.data(), "C64 CARTRIDGE   ", 16);
  f[0x13] = 0x40;  // header length
  f[0x14] = 1;     // version 1.0
  f[0x16] = static_cast<std::uint8_t>(type >> 8);
  f[0x17] = static_cast<std::uint8_t>(type);
  f[0x18] = exrom_low ? 0 : 1;
  f[0x19] = game_low ? 0 : 1;
  std::memcpy(f.data() + 0x20, "VITRINE TEST", 12);
  for (const auto& c : chips) {
    std::vector<std::uint8_t> p(16, 0);
    std::memcpy(p.data(), "CHIP", 4);
    const auto len = static_cast<std::uint32_t>(16 + c.data.size());
    p[4] = static_cast<std::uint8_t>(len >> 24);
    p[5] = static_cast<std::uint8_t>(len >> 16);
    p[6] = static_cast<std::uint8_t>(len >> 8);
    p[7] = static_cast<std::uint8_t>(len);
    p[10] = static_cast<std::uint8_t>(c.bank >> 8);
    p[11] = static_cast<std::uint8_t>(c.bank);
    p[12] = static_cast<std::uint8_t>(c.address >> 8);
    p[13] = static_cast<std::uint8_t>(c.address);
    p[14] = static_cast<std::uint8_t>(c.data.size() >> 8);
    p[15] = static_cast<std::uint8_t>(c.data.size());
    f.insert(f.end(), p.begin(), p.end());
    f.insert(f.end(), c.data.begin(), c.data.end());
  }
  return f;
}

// An 8K ROML image starting with the CBM80 signature, its cold start at $8009 running `code`.
std::vector<std::uint8_t> autostart(const std::vector<std::uint8_t>& code) {
  std::vector<std::uint8_t> r(0x2000, 0xEA);
  r[0] = 0x09;
  r[1] = 0x80;  // cold start $8009
  r[2] = 0x09;
  r[3] = 0x80;  // warm start
  const std::uint8_t sig[5] = {0xC3, 0xC2, 0xCD, 0x38, 0x30};
  std::memcpy(r.data() + 4, sig, 5);
  std::copy(code.begin(), code.end(), r.begin() + 9);
  return r;
}

} // namespace

TEST_CASE("C64 cartridge: a normal 8K cartridge starts itself (CBM80)", "[c64][cart]") {
  auto s = boot();
  // SEI : LDA #$42 : STA $0400 : JMP *
  const auto rom = autostart({0x78, 0xA9, 0x42, 0x8D, 0x00, 0x04, 0x4C, 0x0F, 0x80});
  s->insert_media(cart_slot(*s), crt(0, true, false, {{0, 0x8000, rom}}), "test.crt");
  run(*s, 30);
  CHECK(peek(*s, 0x0400) == 0x42);
}

TEST_CASE("C64 cartridge: an Ocean cartridge switches its banks at $DE00", "[c64][cart]") {
  auto s = boot();
  // in bank 0: copy the routine at $8040 to $C000 and run it; it selects bank 1 and stores what bank 1 has at
  // $8030 to $0401, then bank 0's to $0402.
  //   LDX #$1F : loop LDA $8040,X : STA $C000,X : DEX : BPL loop : JMP $C000
  std::vector<std::uint8_t> code = {0x78, 0xA2, 0x1F, 0xBD, 0x40, 0x80, 0x9D, 0x00, 0xC0, 0xCA, 0x10, 0xF7, 0x4C, 0x00, 0xC0};
  auto bank0 = autostart(code);
  // at $8040: LDA #1 : STA $DE00 : LDA $8030 : STA $0401 : LDA #0 : STA $DE00 : LDA $8030 : STA $0402 : JMP *
  const std::uint8_t routine[] = {0xA9, 0x01, 0x8D, 0x00, 0xDE, 0xAD, 0x30, 0x80, 0x8D, 0x01, 0x04, 0xA9, 0x00, 0x8D,
                                  0x00, 0xDE, 0xAD, 0x30, 0x80, 0x8D, 0x02, 0x04, 0x4C, 0x16, 0xC0};
  std::memcpy(bank0.data() + 0x40, routine, sizeof routine);
  bank0[0x30] = 0x11;
  std::vector<std::uint8_t> bank1(0x2000, 0x22);
  // an 8K Ocean cartridge (as Terminator 2's 512K is: EXROM low, GAME high)
  s->insert_media(cart_slot(*s), crt(5, true, false, {{0, 0x8000, bank0}, {1, 0x8000, bank1}}), "ocean.crt");
  run(*s, 30);
  CHECK(peek(*s, 0x0401) == 0x22);
  CHECK(peek(*s, 0x0402) == 0x11);
  // the cartridge panel's view of it
  const auto* info = s->core().service<emu::CartridgeInfo>();
  REQUIRE(info != nullptr);
  const auto report = info->cartridge_report();
  REQUIRE(report.has_value());
  CHECK(report->type == "Ocean");
  CHECK(report->rom == "16K: 2 banks of 8K");
  CHECK(report->ram.empty());
  CHECK_FALSE(report->freezer);
  const auto live = info->cartridge_live();
  REQUIRE(live.values.size() == 2);
  CHECK(live.values[0].value == "0");
  CHECK(live.values[1].value == "8K");
  REQUIRE(live.lines.size() == 2);
  CHECK(live.lines[0].on);  // EXROM
  CHECK_FALSE(live.lines[1].on);  // GAME
  // a state round-trips with the cartridge in
  const auto state = s->save_state();
  s->load_state(state);
  run(*s, 2);
  CHECK(peek(*s, 0x0402) == 0x11);
}

TEST_CASE("C64 cartridge: an Ultimax cartridge runs from its own reset vector", "[c64][cart]") {
  auto s = boot();
  std::vector<std::uint8_t> romh(0x2000, 0xEA);
  // at $E000: LDA #$5A : STA $0800 : LDA $E000 : STA $0801 : JMP *
  const std::uint8_t code[] = {0xA9, 0x5A, 0x8D, 0x00, 0x08, 0xAD, 0x00, 0xE0, 0x8D, 0x01, 0x08, 0x4C, 0x0B, 0xE0};
  std::memcpy(romh.data(), code, sizeof code);
  romh[0x1FFC] = 0x00;
  romh[0x1FFD] = 0xE0;  // reset vector: $E000
  romh[0x1FFA] = 0x0B;
  romh[0x1FFB] = 0xE0;  // NMI
  romh[0x1FFE] = 0x0B;
  romh[0x1FFF] = 0xE0;  // IRQ
  s->insert_media(cart_slot(*s), crt(0, false, true, {{0, 0xE000, romh}}), "max.crt");
  run(*s, 5);
  CHECK(peek(*s, 0x0800) == 0x5A);
  CHECK(peek(*s, 0x0801) == 0xA9);  // the cartridge at $E000, not the KERNAL
}

namespace {

// The local freezer images (TOSEC; never committed), or empty.
std::vector<std::uint8_t> local_cart(const char* name) {
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "c64" / "carts" / "freezers" / name;
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::unique_ptr<host::Session> boot_commodore() {
  const auto* f = cores::find_core("c64");
  static host::FirmwareManager fw(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "firmware" / "c64",
                                  std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", std::string("C64Pal"));
  sync.set("rom_set", std::string("Commodore"));
  sync.set("drive", std::string("None"));
  emu::SettingsValues settings(f->settings_schema());
  settings.set("signal", std::string("Clean"));
  return std::make_unique<host::Session>(*f, sync, settings, o);
}

// The text screen at $0400 as ASCII (screen codes: letters 1-26, digits and punctuation as is).
std::string screen_text(host::Session& s) {
  std::string t;
  for (int row = 0; row < 25; ++row) {
    for (int col = 0; col < 40; ++col) {
      const auto c = static_cast<std::uint8_t>(peek(s, static_cast<std::uint16_t>(0x0400 + row * 40 + col)) & 0x7F);
      t += c == 0 ? '@' : c < 27 ? static_cast<char>('A' + c - 1) : c >= 32 && c < 64 ? static_cast<char>(c) : '.';
    }
    t += '\n';
  }
  return t;
}

// A checksum of the picture (FNV-1a).
std::uint64_t picture(host::Session& s) {
  const auto view = s.core().video();
  std::uint64_t sum = 0xCBF29CE484222325u;
  for (int y = 0; y < view.height; ++y) {
    const auto* row = view.pixels + static_cast<std::ptrdiff_t>(y) * view.pitch;
    for (int x = 0; x < view.width; ++x) {
      sum = (sum ^ row[x]) * 0x100000001B3u;
    }
  }
  return sum;
}

void press_freeze(host::Session& s) {
  auto in = s.make_input();
  const auto b = s.controller().find_button("Freeze");
  REQUIRE(b.has_value());
  in.set_pressed(*b, true);
  for (int i = 0; i < 3; ++i) {
    s.run_frame(in);
  }
}

} // namespace

TEST_CASE("C64 cartridge: the Action Replay starts, and its Freeze button brings up its menu (local image)",
          "[c64][cart][freezer]") {
  const char* name = "Action Replay v6.0 Professional (1989)(Datel Electronics).crt";
  const auto image = local_cart(name);
  if (image.empty()) {
    SKIP("not here: tests/data/local/c64/carts/freezers/" << name);
  }
  auto s = boot_commodore();
  s->insert_media(cart_slot(*s), image, name);
  run(*s, 200);
  const auto started = screen_text(*s);
  CHECK(started.find("ACTION REPLAY PROFESSIONAL") != std::string::npos);
  CHECK(started.find("F1 - CONFIGURE MEMORY") != std::string::npos);
  press_freeze(*s);
  run(*s, 100);
  const auto frozen = screen_text(*s);
  CHECK(frozen.find("F1 - BACKUP") != std::string::npos);
  CHECK(frozen.find("M - MONITOR") != std::string::npos);
  // and a state taken frozen comes back frozen (the cartridge's RAM and lines)
  const auto state = s->save_state();
  s->load_state(state);
  run(*s, 10);
  CHECK(screen_text(*s) == frozen);
}

// TOSEC's other Action Replays (4.2, 5.0 and 7.5 Professional), each dumped as CRT type 1 (the hardware from the
// Action Replay 5 on): each starts at its menu, and Freeze brings up the freezer's.
TEST_CASE("C64 cartridge: the Action Replay 4.2, 5.0 and 7.5 start and freeze (local images)", "[c64][cart][freezer]") {
  for (const char* name : {"more/Action Replay v4.2 Professional (1988)(Datel Electronics).crt",
                           "more/Action Replay v5.0 Professional (1988)(Datel Electronics).crt",
                           "more/Action Replay v7.5 Professional (1989)(Datel).crt"}) {
    const auto image = local_cart(name);
    if (image.empty()) {
      SKIP("not here: tests/data/local/c64/carts/freezers/" << name);
    }
    INFO(name);
    auto s = boot_commodore();
    s->insert_media(cart_slot(*s), image, name);
    run(*s, 200);
    const auto started = screen_text(*s);
    CHECK(started.find("ACTION REPLAY") != std::string::npos);
    CHECK(started.find("F1 - CONFIGURE MEMORY") != std::string::npos);
    press_freeze(*s);
    run(*s, 100);
    const auto frozen = screen_text(*s);
    INFO(frozen);
    CHECK(frozen.find("BACKUP") != std::string::npos);
  }
}

TEST_CASE("C64 cartridge: the Final Cartridge III starts its desktop (local image)", "[c64][cart][freezer]") {
  const char* name = "Final Cartridge III (1988-12)(Riska H&P).crt";
  const auto image = local_cart(name);
  if (image.empty()) {
    SKIP("not here: tests/data/local/c64/carts/freezers/" << name);
  }
  auto s = boot_commodore();
  s->insert_media(cart_slot(*s), image, name);
  run(*s, 250);
  // the desktop is a bitmap over a screen filled with its colours, not BASIC's READY. (VICE's x64sc, frozen there,
  // takes bank 1's NMI vector and jams at $8E00 as Vitrine does: its freezer is in banks 0 and 3)
  const auto text = screen_text(*s);
  CHECK(text.find("READY.") == std::string::npos);
  CHECK(peek(*s, 0x0400) == 0x16);
}

// Paddles on port 1: the SID's POTX and POTY read the knobs of the port CIA1's PA6 and PA7 select (here port 1, then
// port 2, which has none: $FF), turned by the controller's axes (a knob turned right counts lower), and their fire
// buttons pull the joystick's left and right lines. The SID counts once every 512 cycles, so a read just after
// the select changes still gives the other port's count; the program waits 1280 cycles before reading.
TEST_CASE("C64 paddles: the SID reads the knobs of the port CIA1 selects", "[c64][paddles]") {
  auto s = boot("Paddles");
  const auto& c = s->controller();
  const auto x = c.find_axis("P1 Paddle X"), y = c.find_axis("P1 Paddle Y");
  const auto fire = c.find_button("P1 Paddle X Fire");
  REQUIRE(x.has_value());
  REQUIRE(y.has_value());
  REQUIRE(fire.has_value());
  // SEI : LDA #$C0 : STA $DC02 (PA6, PA7 out)
  // loop: LDA #$40 : STA $DC00 : LDA $D419 : STA $0404 (at once) : LDX #0 : DEX : BNE *-1 (1280 cycles)
  //       LDA $D419 : STA $0400 : LDA $D41A : STA $0401 : LDA $DC01 : STA $0403
  //       LDA #$80 : STA $DC00 : LDA $D419 : STA $0405 (at once) : LDX #0 : DEX : BNE *-1
  //       LDA $D419 : STA $0402 : JMP loop
  const auto rom = autostart({0x78, 0xA9, 0xC0, 0x8D, 0x02, 0xDC,                                   // $8009
                              0xA9, 0x40, 0x8D, 0x00, 0xDC, 0xAD, 0x19, 0xD4, 0x8D, 0x04, 0x04,  // $800F
                              0xA2, 0x00, 0xCA, 0xD0, 0xFD,
                              0xAD, 0x19, 0xD4, 0x8D, 0x00, 0x04, 0xAD, 0x1A, 0xD4, 0x8D, 0x01, 0x04,
                              0xAD, 0x01, 0xDC, 0x8D, 0x03, 0x04,
                              0xA9, 0x80, 0x8D, 0x00, 0xDC, 0xAD, 0x19, 0xD4, 0x8D, 0x05, 0x04,
                              0xA2, 0x00, 0xCA, 0xD0, 0xFD,
                              0xAD, 0x19, 0xD4, 0x8D, 0x02, 0x04,
                              0x4C, 0x0F, 0x80});
  s->insert_media(cart_slot(*s), crt(0, true, false, {{0, 0x8000, rom}}), "paddles.crt");
  auto in = s->make_input();
  in.set_axis(*x, 55);   // POTX 200
  in.set_axis(*y, 245);  // POTY 10
  in.set_pressed(*fire, true);
  for (int i = 0; i < 30; ++i) {
    s->run_frame(in);
  }
  CHECK(peek(*s, 0x0400) == 200);
  CHECK(peek(*s, 0x0401) == 10);
  CHECK(peek(*s, 0x0402) == 0xFF);        // port 2: nothing plugged in
  CHECK(peek(*s, 0x0404) == 0xFF);        // just after selecting port 1: still port 2's count
  CHECK(peek(*s, 0x0405) == 200);         // just after selecting port 2: still port 1's
  CHECK((peek(*s, 0x0403) & 0x04) == 0);  // paddle X's fire: port 1's left line, low
}

// A 1351 mouse on port 1: POTX and POTY give its position counters modulo 64 in bits 1-6 (Y counting up the screen),
// moved by the controller's relative axes each frame; its left button is the fire line. The counters are in the
// savestate.
TEST_CASE("C64 1351 mouse: the POT lines carry its position", "[c64][paddles]") {
  auto s = boot("Mouse");
  const auto& c = s->controller();
  const auto x = c.find_axis("P1 Mouse X"), y = c.find_axis("P1 Mouse Y");
  const auto left = c.find_button("P1 Mouse Left");
  REQUIRE(x.has_value());
  REQUIRE(y.has_value());
  REQUIRE(left.has_value());
  // as the paddle test's program: POTX to $0400, POTY to $0401, port B to $0403
  const auto rom = autostart({0x78, 0xA9, 0xC0, 0x8D, 0x02, 0xDC,
                              0xA9, 0x40, 0x8D, 0x00, 0xDC, 0xAD, 0x19, 0xD4, 0x8D, 0x00, 0x04,
                              0xAD, 0x1A, 0xD4, 0x8D, 0x01, 0x04, 0xAD, 0x01, 0xDC, 0x8D, 0x03, 0x04,
                              0x4C, 0x0F, 0x80});
  s->insert_media(cart_slot(*s), crt(0, true, false, {{0, 0x8000, rom}}), "mouse.crt");
  run(*s, 20);
  auto in = s->make_input();
  in.set_axis(*x, 5);
  in.set_axis(*y, 3);  // down the screen: its Y counts down
  in.set_pressed(*left, true);
  s->run_frame(in);
  run(*s, 2);
  CHECK(peek(*s, 0x0400) == 10);
  CHECK(peek(*s, 0x0401) == ((0x100 - 3) & 0x3F) << 1);
  CHECK((peek(*s, 0x0403) & 0x10) != 0);  // released again
  in.set_pressed(*left, false);
  in.set_axis(*x, 60);  // 65: wraps to 1
  in.set_axis(*y, 0);
  s->run_frame(in);
  run(*s, 2);
  CHECK(peek(*s, 0x0400) == 2);
  // the position survives a savestate
  const auto state = s->save_state();
  in.set_axis(*x, 10);
  s->run_frame(in);
  run(*s, 2);
  CHECK(peek(*s, 0x0400) == 22);
  s->load_state(state);
  run(*s, 2);
  CHECK(peek(*s, 0x0400) == 2);
}

// A Retro Replay (CRT type 36) built here: 64K in eight banks, bank n's first byte n * $11. It starts in 8K mode with
// bank 0 (its CBM80 code copies a routine to $C000), switches banks and its RAM in through $DE00, keeps its RAM's
// last page in I/O 2, takes $DE01's AllowBank only once, and on the Freeze button runs bank 0's NMI vector from $E000
// in Ultimax.
TEST_CASE("C64 cartridge: the Retro Replay's banks, RAM, $DE01 and freeze", "[c64][cart]") {
  auto s = boot();
  std::vector<ChipSpec> chips;
  for (std::uint16_t b = 0; b < 8; ++b) {
    std::vector<std::uint8_t> rom(0x2000, static_cast<std::uint8_t>(b * 0x11));
    if (b == 0) {
      // SEI : LDX #0 : copy: LDA $8100,X : STA $C000,X : INX : BNE copy : JMP $C000
      rom = autostart({0x78, 0xA2, 0x00, 0xBD, 0x00, 0x81, 0x9D, 0x00, 0xC0, 0xE8, 0xD0, 0xF7, 0x4C, 0x00, 0xC0});
      const std::vector<std::uint8_t> routine = {0xA9, 0x08, 0x8D, 0x00, 0xDE, 0xAD, 0x00, 0x80, 0x8D, 0x00, 0x04, 0xA9, 0x20, 0x8D, 0x00, 0xDE, 0xA9, 0x77, 0x8D, 0x00, 0xDF, 0xAD, 0x00, 0xDF, 0x8D, 0x01, 0x04, 0xA9, 0x02, 0x8D, 0x01, 0xDE, 0xAD, 0x00, 0xDE, 0x8D, 0x02, 0x04, 0xA9, 0x00, 0x8D, 0x01, 0xDE, 0xAD, 0x00, 0xDE, 0x8D, 0x03, 0x04, 0x4C, 0x31, 0xC0};
      std::copy(routine.begin(), routine.end(), rom.begin() + 0x100);
      // frozen: the NMI vector at $FFFA (bank 0's last bytes, at $E000 in Ultimax) to $F000: LDA #$EE : STA $0404
      // : JMP *
      const std::vector<std::uint8_t> nmi = {0xA9, 0xEE, 0x8D, 0x04, 0x04, 0x4C, 0x05, 0xF0};
      std::copy(nmi.begin(), nmi.end(), rom.begin() + 0x1000);
      rom[0x1FFA] = 0x00;
      rom[0x1FFB] = 0xF0;
    }
    chips.push_back({b, 0x8000, rom});
  }
  s->insert_media(cart_slot(*s), crt(36, true, false, chips), "rr.crt");
  run(*s, 30);
  CHECK(peek(*s, 0x0400) == 0x11);  // bank 1
  CHECK(peek(*s, 0x0401) == 0x77);  // its RAM in I/O 2
  CHECK(peek(*s, 0x0402) == 0x02);  // AllowBank
  CHECK(peek(*s, 0x0403) == 0x02);  // ... kept: $DE01's bits are written once
  const auto* info = s->core().service<emu::CartridgeInfo>();
  REQUIRE(info != nullptr);
  const auto report = info->cartridge_report();
  REQUIRE(report.has_value());
  CHECK(report->type == "Retro Replay");
  CHECK(report->freezer);
  CHECK(report->ram == "32K");
  press_freeze(*s);
  run(*s, 5);
  CHECK(peek(*s, 0x0404) == 0xEE);
}

// An Atomic Power (CRT type 9) built here: the Action Replay but for its extra mode ($DE00 = $22): 16K, the ROM at
// ROML, its RAM at $A000 (written there) and the same RAM's last page in I/O 2.
TEST_CASE("C64 cartridge: the Atomic Power's RAM at $A000", "[c64][cart]") {
  auto s = boot();
  std::vector<ChipSpec> chips;
  for (std::uint16_t b = 0; b < 4; ++b) {
    std::vector<std::uint8_t> rom(0x2000, static_cast<std::uint8_t>(b * 0x11));
    if (b == 0) {
      rom = autostart({0x78, 0xA2, 0x00, 0xBD, 0x00, 0x81, 0x9D, 0x00, 0xC0, 0xE8, 0xD0, 0xF7, 0x4C, 0x00, 0xC0});
      const std::vector<std::uint8_t> routine = {0xA9, 0x22, 0x8D, 0x00, 0xDE, 0xA9, 0x5A, 0x8D, 0x00, 0xA0, 0xAD, 0x00, 0xA0, 0x8D, 0x00, 0x04, 0xA9, 0x33, 0x8D, 0x00, 0xBF, 0xAD, 0x00, 0xDF, 0x8D, 0x01, 0x04, 0xAD, 0x04, 0x80, 0x8D, 0x02, 0x04, 0x4C, 0x21, 0xC0};
      std::copy(routine.begin(), routine.end(), rom.begin() + 0x100);
    }
    chips.push_back({b, 0x8000, rom});
  }
  s->insert_media(cart_slot(*s), crt(9, true, false, chips), "ap.crt");
  run(*s, 30);
  CHECK(peek(*s, 0x0400) == 0x5A);
  CHECK(peek(*s, 0x0401) == 0x33);
  CHECK(peek(*s, 0x0402) == 0xC3);
  const auto report = s->core().service<emu::CartridgeInfo>()->cartridge_report();
  REQUIRE(report.has_value());
  CHECK(report->type == "Atomic Power");
  CHECK(report->freezer);
}

// A Super Snapshot 5 (CRT type 20) built here: four 16K banks. It starts in Ultimax from its own reset vector (bank 0's
// ROMH at $E000) with its RAM at ROML; I/O 1 reads the bank's $9E00 page; a write to $DE00 switches the bank (the
// same code in banks 0 and 1); the Freeze button runs bank 0's NMI vector.
TEST_CASE("C64 cartridge: the Super Snapshot 5 starts in Ultimax, banks and freezes", "[c64][cart]") {
  auto s = boot();
  std::vector<ChipSpec> chips;
  const std::vector<std::uint8_t> code = {0xA9, 0x5A, 0x8D, 0x00, 0x80, 0xAD, 0x00, 0x80, 0x8D, 0x00, 0x04, 0xAD, 0x05, 0xDE, 0x8D, 0x01, 0x04, 0xA9, 0x04, 0x8D, 0x00, 0xDE, 0xAD, 0x05, 0xDE, 0x8D, 0x02, 0x04, 0xAD, 0x00, 0x80, 0x8D, 0x03, 0x04, 0x4C, 0x22, 0xE0};
  // the NMI: LDA #$EE : STA $0404 : JMP *
  const std::vector<std::uint8_t> nmi = {0xA9, 0xEE, 0x8D, 0x04, 0x04, 0x4C, 0x05, 0xE1};
  for (std::uint16_t b = 0; b < 4; ++b) {
    std::vector<std::uint8_t> rom(0x4000, 0xEA);
    rom[0x1E05] = static_cast<std::uint8_t>(0x9E + b);
    std::copy(code.begin(), code.end(), rom.begin() + 0x2000);
    std::copy(nmi.begin(), nmi.end(), rom.begin() + 0x2100);
    rom[0x3FFA] = 0x00;
    rom[0x3FFB] = 0xE1;
    rom[0x3FFC] = 0x00;
    rom[0x3FFD] = 0xE0;
    chips.push_back({b, 0x8000, rom});
  }
  s->insert_media(cart_slot(*s), crt(20, false, true, chips), "ss5.crt");
  run(*s, 10);
  CHECK(peek(*s, 0x0400) == 0x5A);
  CHECK(peek(*s, 0x0401) == 0x9E);
  CHECK(peek(*s, 0x0402) == 0x9F);
  CHECK(peek(*s, 0x0403) == 0x5A);
  const auto report = s->core().service<emu::CartridgeInfo>()->cartridge_report();
  REQUIRE(report.has_value());
  CHECK(report->type == "Super Snapshot 5");
  CHECK(report->freezer);
  press_freeze(*s);
  run(*s, 5);
  CHECK(peek(*s, 0x0404) == 0xEE);
}

// An Action Replay 4 (CRT type 30) built here: four 8K banks, bank 1 there at the start. I/O 2 reads the bank's last
// page; $DE00 switches the bank (bits 0 and 4); the Freeze button runs bank 0's NMI vector in Ultimax.
TEST_CASE("C64 cartridge: the Action Replay 4's own hardware banks and freezes", "[c64][cart]") {
  auto s = boot();
  // SEI : LDA $DF05 : STA $0400 : LDA #$1B : STA $DE00 : LDA $DF05 : STA $0401 : JMP *
  const std::vector<std::uint8_t> code = {0x78, 0xAD, 0x05, 0xDF, 0x8D, 0x00, 0x04, 0xA9, 0x1B, 0x8D, 0x00,
                                          0xDE, 0xAD, 0x05, 0xDF, 0x8D, 0x01, 0x04, 0x4C, 0x1B, 0x80};
  // the NMI: INC $0404 : JMP *
  const std::vector<std::uint8_t> nmi = {0xEE, 0x04, 0x04, 0x4C, 0x03, 0xE1};
  std::vector<ChipSpec> chips;
  for (std::uint16_t b = 0; b < 4; ++b) {
    auto rom = autostart(code);
    std::copy(nmi.begin(), nmi.end(), rom.begin() + 0x100);
    rom[0x1F05] = static_cast<std::uint8_t>(0x40 + b);
    rom[0x1FFA] = 0x00;
    rom[0x1FFB] = 0xE1;
    chips.push_back({b, 0x8000, rom});
  }
  s->insert_media(cart_slot(*s), crt(30, true, false, chips), "ar4.crt");
  run(*s, 30);
  CHECK(peek(*s, 0x0400) == 0x41);
  CHECK(peek(*s, 0x0401) == 0x43);
  const auto report = s->core().service<emu::CartridgeInfo>()->cartridge_report();
  REQUIRE(report.has_value());
  CHECK(report->type == "Action Replay 4");
  CHECK(report->freezer);
  const auto before = peek(*s, 0x0404);
  press_freeze(*s);
  run(*s, 5);
  CHECK(peek(*s, 0x0404) == static_cast<std::uint8_t>(before + 1));
}

// The freezers before the Action Replay 5, and the Super Snapshots with the 5, from real images: each starts as it
// should, and its button stops the program.
TEST_CASE("C64 cartridge: the early Action Replays and Super Snapshots (local images)", "[c64][cart][freezer]") {
  struct Early {
    const char* file;
    const char* started;
    const char* frozen; // "" where its menu isn't on the screen at $0400
  };
  for (const Early& e :
       std::vector<Early>{{"Action_Replay/Action_Replay_MK1_1986.crt", "LOADER", ""},
                          {"Action_Replay/Action_Replay_MK2_1986_PAL_v2.crt", "LOADER", ""},
                          {"Action_Replay/Action_Replay_MK3_1987_PAL_v2.crt", "DISK FASTLOAD INSTALLED", ""},
                          {"Action_Replay/Action_Replay_MK4_1988_PAL.crt", "FASTLOAD V4.0", ""},
                          {"Super_Snapshot/Super_Snapshot_v2.0_Plus_B.crt", "SETUP FOR SNAPSHOT", "SUB-SYSTEM MENU"},
                          {"Super_Snapshot/Super_Snapshot_v3.01_1988_NTSC.crt", "EXTENDED LIFE", "SUB-SYSTEM MENU"},
                          {"Super_Snapshot/Super_Snapshot_v4.0_1989_PAL.crt", "EXTENDED LIFE", "SPRITE MONITOR"},
                          {"Super_Snapshot/Super_Snapshot_v5.22_v1_1990_PAL.crt", "EXTENDED LIFE", "GAME MASTER"},
                          {"Super_Snapshot/Snapshot64_v2_1985.crt", "READY.", ""}}) {
    const auto path = std::string("../../freezers/") + e.file;
    const auto image = local_cart(path.c_str());
    if (image.empty()) {
      SKIP("not here: tests/data/local/c64/freezers/" << e.file);
    }
    INFO(e.file);
    auto s = boot_commodore();
    s->insert_media(cart_slot(*s), image, e.file);
    run(*s, 200);
    const auto started = screen_text(*s);
    INFO(started);
    CHECK(started.find(e.started) != std::string::npos);
    const auto before = picture(*s);
    press_freeze(*s);
    run(*s, 100);
    CHECK(picture(*s) != before);
    CHECK(screen_text(*s).find(e.frozen) != std::string::npos);
    // a state taken frozen goes on as it was
    const auto state = s->save_state();
    run(*s, 20);
    const auto later = picture(*s);
    s->load_state(state);
    run(*s, 20);
    CHECK(picture(*s) == later);
  }
}

// The Action Replay 3 and 4 let the program go on (F3), and freeze it again. The program is a loop in RAM: at
// BASIC's prompt the 4 waits for keys in its own ROM, which F3 switches off.
TEST_CASE("C64 cartridge: the Action Replay 3 and 4 freeze a second time (local images)", "[c64][cart][freezer]") {
  for (const char* file : {"Action_Replay_MK3_1987_PAL_v2.crt", "Action_Replay_MK4_1988_PAL.crt"}) {
    const auto path = std::string("../../freezers/Action_Replay/") + file;
    const auto image = local_cart(path.c_str());
    if (image.empty()) {
      SKIP("not here: tests/data/local/c64/freezers/Action_Replay/" << file);
    }
    INFO(file);
    auto s = boot_commodore();
    s->insert_media(cart_slot(*s), image, file);
    run(*s, 200);
    auto* memory = s->core().service<emu::MemoryDomains>()->main_memory();
    const std::string line = "SYS49152\r";
    const std::array<std::uint8_t, 6> loop = {0xEE, 0x00, 0x04, 0x4C, 0x00, 0xC0}; // INC $0400 : JMP $C000
    for (std::size_t i = 0; i < loop.size(); ++i) {
      memory->poke(0xC000 + i, loop[i]);
    }
    for (std::size_t i = 0; i < line.size(); ++i) {
      memory->poke(0x0277 + i, static_cast<std::uint8_t>(line[i])); // the keyboard's buffer
    }
    memory->poke(0xC6, static_cast<std::uint8_t>(line.size()));
    run(*s, 30);
    const auto counting = [&] {
      const auto before = peek(*s, 0x0400);
      run(*s, 1);
      return peek(*s, 0x0400) != before;
    };
    REQUIRE(counting());
    press_freeze(*s);
    run(*s, 100);
    const auto menu = picture(*s);
    auto in = s->make_input();
    const auto f3 = s->controller().find_button("Key F3");
    REQUIRE(f3.has_value());
    in.set_pressed(*f3, true);
    for (int i = 0; i < 5; ++i) {
      s->run_frame(in);
    }
    run(*s, 100);
    CHECK(picture(*s) != menu);
    CHECK(counting());
    press_freeze(*s);
    run(*s, 100);
    CHECK(picture(*s) == menu);
  }
}

// The datasette's motor runs up: the tape starts moving about 32,000 cycles (VICE's delay) after the port's motor
// line goes on, not at once; and runs down: it keeps moving as long after the line goes off.
TEST_CASE("C64 datasette: the motor runs up and down", "[c64][tape]") {
  auto s = boot();
  // a C64 TAP of 4000 medium pulses
  std::vector<std::uint8_t> tap = {'C', '6', '4', '-', 'T', 'A', 'P', 'E', '-', 'R', 'A', 'W', 1, 0, 0, 0};
  const std::uint32_t n = 4000;
  for (int i = 0; i < 4; ++i) {
    tap.push_back(static_cast<std::uint8_t>(n >> (8 * i)));
  }
  tap.insert(tap.end(), n, 0x40);
  const auto slots = s->core().service<emu::MediaBay>()->slots();
  std::size_t tape = 0;
  while (tape < slots.size() && slots[tape].id != "tape") {
    ++tape;
  }
  REQUIRE(tape < slots.size());
  s->insert_media(tape, tap, "pulses.tap");
  // a cartridge whose code sets the port (its cold start comes before the KERNAL's IOINIT: the port's pins are all
  // inputs, the motor's line on), waits for $02 to change, then turns the motor on ($01 bit 5 low) or off
  // SEI : LDA #$37 : STA $01 : LDA #$2F : STA $00 (the data first: with $00 first, $01's 0 banks the cartridge out)
  // : LDA #0 : STA $02
  // loop: LDA $02 : BEQ loop : CMP #1 : BNE off : LDA #$17 : STA $01 : LDA #0 : STA $02 : JMP loop
  // off: LDA #$37 : STA $01 : LDA #0 : STA $02 : JMP loop
  const auto rom = autostart({0x78, 0xA9, 0x37, 0x85, 0x01, 0xA9, 0x2F, 0x85, 0x00, 0xA9, 0x00, 0x85, 0x02,  // $8009
                              0xA5, 0x02, 0xF0, 0xFC,                          // $8016: LDA $02 : BEQ $8016
                              0xC9, 0x01, 0xD0, 0x0B,                          // $801A: CMP #1 : BNE $8029
                              0xA9, 0x17, 0x85, 0x01, 0xA9, 0x00, 0x85, 0x02,  // $801E
                              0x4C, 0x16, 0x80,                                // $8026: JMP $8016
                              0xA9, 0x37, 0x85, 0x01, 0xA9, 0x00, 0x85, 0x02,  // $8029
                              0x4C, 0x16, 0x80});
  s->insert_media(cart_slot(*s), crt(0, true, false, {{0, 0x8000, rom}}), "motor.crt");
  run(*s, 10);
  const auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  auto in = s->make_input();
  in.set_pressed(*s->controller().find_button("Play Tape"), true);
  s->run_frame(in);
  run(*s, 1);
  CHECK_FALSE(deck->playing());  // PLAY down, the motor off
  auto* bus = s->core().service<emu::MemoryDomains>()->main_memory();
  bus->poke(0x02, 1);  // the motor on
  run(*s, 1);          // (a PAL frame: 19,656 cycles)
  CHECK_FALSE(deck->playing());
  run(*s, 2);
  CHECK(deck->playing());
  bus->poke(0x02, 2);  // the motor off: the tape runs on
  run(*s, 1);
  CHECK(deck->playing());
  run(*s, 2);
  CHECK_FALSE(deck->playing());
}

// A second SID at $D420 (the sync setting "Second SID"): a tone written there is heard on the right; the first SID,
// left alone, is silent on the left.
TEST_CASE("C64 second SID: at $D420, heard on the right", "[c64][sid]") {
  auto s = boot("Joystick", "D420");
  // SEI : the tone on the SID at $D420 (frequency, volume, sustain, sawtooth with the gate) : JMP *
  const auto rom = autostart({0x78, 0xA9, 0x20, 0x8D, 0x21, 0xD4, 0xA9, 0x0F, 0x8D, 0x38, 0xD4, 0xA9, 0xF0, 0x8D, 0x26,
                              0xD4, 0xA9, 0x21, 0x8D, 0x24, 0xD4, 0x4C, 0x1E, 0x80});
  s->insert_media(cart_slot(*s), crt(0, true, false, {{0, 0x8000, rom}}), "sid2.crt");
  run(*s, 20);
  int lmin = 0, lmax = 0, rmin = 0, rmax = 0;
  for (int f = 0; f < 10; ++f) {
    run(*s, 1);
    const auto a = s->core().audio().samples;
    for (std::size_t i = 0; i + 1 < a.size(); i += 2) {
      lmin = std::min<int>(lmin, a[i]);
      lmax = std::max<int>(lmax, a[i]);
      rmin = std::min<int>(rmin, a[i + 1]);
      rmax = std::max<int>(rmax, a[i + 1]);
    }
  }
  CHECK(rmax - rmin > 2000);
  CHECK(lmax - lmin < (rmax - rmin) / 8);  // (the first SID's output still settling after the power-on)
  // the state keeps it
  const auto state = s->save_state();
  run(*s, 1);
  const auto before = s->core().audio().samples;
  const std::vector<std::int16_t> want(before.begin(), before.end());
  s->load_state(state);
  run(*s, 1);
  const auto after = s->core().audio().samples;
  CHECK(std::vector<std::int16_t>(after.begin(), after.end()) == want);
}

namespace {

// A CRT's CHIP packet for a bank and address, or nullptr.
const std::uint8_t* crt_chip(const std::vector<std::uint8_t>& f, int bank, int address) {
  for (std::size_t at = 0x40; at + 16 <= f.size();) {
    const std::size_t len = static_cast<std::size_t>(f[at + 4]) << 24 | static_cast<std::size_t>(f[at + 5]) << 16 |
                            static_cast<std::size_t>(f[at + 6]) << 8 | f[at + 7];
    if ((f[at + 10] << 8 | f[at + 11]) == bank && (f[at + 12] << 8 | f[at + 13]) == address) {
      return f.data() + at + 16;
    }
    at += len;
  }
  return nullptr;
}

} // namespace

// An EasyFlash game saving to its flash, as EasyAPI does: the unlock cycles and the program command to ROML's chip,
// polling DQ7 until the byte is in; then the chip's IDs (autoselect). The cartridge is then written: it comes back
// as a CRT with the byte in, and a savestate keeps it (decision 20).
TEST_CASE("C64 cartridge: an EasyFlash programs its flash, and the written cartridge comes back as a CRT",
          "[c64][cart][easyflash]") {
  auto s = boot();
  std::vector<std::uint8_t> romh(0x2000, 0xEA);
  const std::uint8_t code[] = {
      0x78,                    // E000 SEI
      0xA9, 0xAA, 0x8D, 0x55, 0x85,  // LDA #$AA : STA $8555
      0xA9, 0x55, 0x8D, 0xAA, 0x82,  // LDA #$55 : STA $82AA
      0xA9, 0xA0, 0x8D, 0x55, 0x85,  // LDA #$A0 : STA $8555
      0xA9, 0x5A, 0x8D, 0x00, 0x81,  // LDA #$5A : STA $8100 (programs it)
      0xAD, 0x00, 0x81,        // E015 wait: LDA $8100
      0xC9, 0x5A,              // CMP #$5A (DQ7 is bit 7's complement until done)
      0xD0, 0xF9,              // BNE wait
      0xA9, 0xAA, 0x8D, 0x55, 0x85,  // the IDs: unlock, 90
      0xA9, 0x55, 0x8D, 0xAA, 0x82,
      0xA9, 0x90, 0x8D, 0x55, 0x85,
      0xAD, 0x00, 0x80, 0x8D, 0x00, 0x08,  // LDA $8000 : STA $0800 (the maker)
      0xAD, 0x01, 0x80, 0x8D, 0x01, 0x08,  // LDA $8001 : STA $0801 (the device)
      0xA9, 0xF0, 0x8D, 0x00, 0x80,  // LDA #$F0 : STA $8000 (back to reading)
      0xAD, 0x00, 0x81, 0x8D, 0x02, 0x08,  // LDA $8100 : STA $0802
      0x4C, 0x42, 0xE0,        // E042 JMP *
  };
  std::memcpy(romh.data(), code, sizeof code);
  REQUIRE(romh[0x42] == 0x4C);
  romh[0x1FFC] = 0x00;
  romh[0x1FFD] = 0xE0;  // reset: $E000
  for (const int v : {0x1FFA, 0x1FFE}) {
    romh[static_cast<std::size_t>(v)] = 0x42;
    romh[static_cast<std::size_t>(v + 1)] = 0xE0;
  }
  std::vector<std::uint8_t> roml(0x2000, 0xFF);
  roml[0x100] = 0xFF;
  const auto image = crt(32, true, false, {{0, 0x8000, roml}, {0, 0xA000, romh}});
  const auto slot = cart_slot(*s);
  s->insert_media(slot, image, "ef.crt");
  CHECK_FALSE(s->core().service<emu::MediaBay>()->written(slot, 0).has_value());
  run(*s, 5);
  CHECK(peek(*s, 0x0800) == 0x01);  // AMD
  CHECK(peek(*s, 0x0801) == 0xA4);  // the Am29F040B
  CHECK(peek(*s, 0x0802) == 0x5A);
  const auto written = s->core().service<emu::MediaBay>()->written(slot, 0);
  REQUIRE(written.has_value());
  CHECK(written->extension == "crt");
  const auto* chip = crt_chip(written->image, 0, 0x8000);
  REQUIRE(chip != nullptr);
  CHECK(chip[0x100] == 0x5A);
  CHECK(chip[0x101] == 0xFF);
  const auto* high = crt_chip(written->image, 0, 0xA000);
  REQUIRE(high != nullptr);
  CHECK(std::equal(romh.begin(), romh.end(), high));
  CHECK(std::equal(image.begin(), image.begin() + 0x40, written->image.begin()));  // the header as it was
  // the cartridge panel says so
  const auto live = s->core().service<emu::CartridgeInfo>()->cartridge_live();
  const auto flash = std::find_if(live.values.begin(), live.values.end(), [](const auto& v) { return v.label == "Flash"; });
  REQUIRE(flash != live.values.end());
  CHECK(flash->value == "Saved to");

  // a savestate keeps what was written: in another machine with the cartridge as it came, the state brings it back
  const auto state = s->save_state();
  auto t = boot();
  t->insert_media(cart_slot(*t), image, "ef.crt");
  run(*t, 1);
  t->load_state(state);
  const auto again = t->core().service<emu::MediaBay>()->written(cart_slot(*t), 0);
  REQUIRE(again.has_value());
  CHECK(again->image == written->image);
}

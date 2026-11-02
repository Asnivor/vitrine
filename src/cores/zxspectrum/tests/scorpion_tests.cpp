// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Scorpion ZS-256 model. Its ROM can't be committed, so these run only with it in
// tests/data/local/firmware/zxspectrum/ (Scorpion ZS-256 ROM v2.94, 64K); otherwise they skip.

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

const emu::CoreFactory& zx() {
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  return *f;
}

host::FirmwareManager& firmware() {
  static host::FirmwareManager fw(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware/zxspectrum",
                                  std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  return fw;
}

host::SessionOptions options() {
  host::SessionOptions o;
  o.firmware = firmware().provider(zx().firmware());
  return o;
}

bool have_rom() {
  for (const auto& r : zx().firmware()) {
    if (r.id == "zx.romscorpion") {
      return firmware().resolve(r).found();
    }
  }
  return false;
}

// No Kempston: the service monitor waits on IN (&1F) with bits 5-7 set, which a Kempston clears.
emu::SettingsValues sync_settings() {
  emu::SettingsValues sync(zx().sync_schema());
  sync.set("machine", "Scorpion256");
  sync.set("joystick1", "NULL");
  return sync;
}

std::unique_ptr<host::Session> boot() {
  return std::make_unique<host::Session>(zx(), sync_settings(), emu::SettingsValues(zx().settings_schema()), options());
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

void press(host::Session& s, const std::string& control, int frames = 4) {
  auto in = s.make_input();
  const auto& buttons = s.controller().buttons();
  bool found = false;
  for (std::size_t i = 0; i < buttons.size(); ++i) {
    if (buttons[i].name == control) {
      in.set_pressed(i, true);
      found = true;
    }
  }
  REQUIRE(found);
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in);
  }
  run(s, 8);
}

// Pixels in a band of rows that differ from the band's first pixel (text on a plain paper).
int ink_in(host::Session& s, int y0, int y1) {
  const auto v = s.core().video();
  const auto paper = v.row(y0)[0];
  int n = 0;
  for (int y = y0; y < y1; ++y) {
    for (const auto px : v.row(y)) {
      n += px != paper ? 1 : 0;
    }
  }
  return n;
}

} // namespace

TEST_CASE("Scorpion ZS-256: boots to its menu", "[zx][scorpion][local]") {
  if (!have_rom()) {
    SKIP("the Scorpion ROM is not in tests/data/local/firmware/zxspectrum");
  }
  auto s = boot();
  run(*s, 300);
  CHECK(ink_in(*s, 0, s->core().video().height) > 500);
}

TEST_CASE("Scorpion ZS-256: port &1FFD pages the upper 128K and RAM at &0000", "[zx][scorpion][local]") {
  if (!have_rom()) {
    SKIP("the Scorpion ROM is not in tests/data/local/firmware/zxspectrum");
  }
  auto s = boot();
  run(*s, 300);
  // Page 0 at &C000 gets &AA, page 8 (&1FFD bit 4) &55; then RAM page 0 at &0000 (&1FFD bit 0) gets
  // &77. Results go to &9000-&9002.
  const std::vector<std::uint8_t> program = {
      0xF3,                                      // DI
      0x01, 0xFD, 0x7F, 0x3E, 0x10, 0xED, 0x79,  // LD BC,&7FFD : LD A,&10 : OUT (C),A (page 0, ROM 1)
      0x01, 0xFD, 0x1F, 0xAF, 0xED, 0x79,        // LD BC,&1FFD : XOR A : OUT (C),A
      0x3E, 0xAA, 0x32, 0x00, 0xC0,              // LD A,&AA : LD (&C000),A
      0x3E, 0x10, 0xED, 0x79,                    // LD A,&10 : OUT (C),A (page 8)
      0x3E, 0x55, 0x32, 0x00, 0xC0,              // LD A,&55 : LD (&C000),A
      0x3A, 0x00, 0xC0, 0x32, 0x00, 0x90,        // LD A,(&C000) : LD (&9000),A
      0xAF, 0xED, 0x79,                          // XOR A : OUT (C),A (page 0)
      0x3A, 0x00, 0xC0, 0x32, 0x01, 0x90,        // LD A,(&C000) : LD (&9001),A
      0x3E, 0x01, 0xED, 0x79,                    // LD A,&01 : OUT (C),A (RAM page 0 at &0000)
      0x3E, 0x77, 0x32, 0x00, 0x00,              // LD A,&77 : LD (&0000),A
      0x3A, 0x00, 0x00, 0x32, 0x02, 0x90,        // LD A,(&0000) : LD (&9002),A
      0xAF, 0xED, 0x79,                          // XOR A : OUT (C),A (the ROM again)
      0x18, 0xFE,                                // JR $
  };
  auto* domains = s->core().service<emu::MemoryDomains>();
  auto* bus = domains->find("System Bus");
  REQUIRE(bus != nullptr);
  for (std::size_t i = 0; i < program.size(); ++i) {
    bus->poke(0x8000 + i, program[i]);
  }
  REQUIRE(s->core().service<emu::Debuggable>()->set_register("PC", 0x8000));
  run(*s, 2);
  CHECK(bus->peek(0x9000) == 0x55);  // page 8 holds its own byte
  CHECK(bus->peek(0x9001) == 0xAA);  // and page 0 kept its own
  CHECK(bus->peek(0x9002) == 0x77);  // RAM was at &0000
  auto* page8 = domains->find("RAM - BANK 8");
  auto* page0 = domains->find("RAM - BANK 0");
  REQUIRE(page8 != nullptr);
  REQUIRE(page0 != nullptr);
  CHECK(page8->peek(0) == 0x55);
  CHECK(page0->peek(0) == 0x77);
  CHECK(bus->peek(0x0000) != 0x77);  // the ROM is back
}

TEST_CASE("Scorpion ZS-256: 48 TR-DOS starts TR-DOS and reports no disk", "[zx][scorpion][local]") {
  if (!have_rom()) {
    SKIP("the Scorpion ROM is not in tests/data/local/firmware/zxspectrum");
  }
  auto s = boot();
  run(*s, 300);
  const int menu = ink_in(*s, 0, s->core().video().height);
  press(*s, "Key Up Cursor");  // the menu wraps round to its last item, 48 TR-DOS
  press(*s, "Key Return");
  run(*s, 300);
  // TR-DOS clears the screen for its banner, then "Disc Error" and the A> prompt: far less ink than
  // the menu, but some.
  const int trdos = ink_in(*s, 0, s->core().video().height);
  INFO("menu " << menu << ", TR-DOS " << trdos);
  CHECK(trdos > 100);
  CHECK(trdos < menu / 2);
}

// The magic button: the NMI pages in ROM 2 through &1FFD (as Fuse's z80_nmi), whose &0066 is the Shadow service
// monitor: its main menu on a cyan screen. Its "0. Continue program" puts the 128 menu back as it was.
TEST_CASE("Scorpion ZS-256: the magic button opens the service monitor", "[zx][scorpion][local]") {
  if (!have_rom()) {
    SKIP("the Scorpion ROM is not in tests/data/local/firmware/zxspectrum");
  }
  auto s = boot();
  run(*s, 300);
  const auto frame = [&] {
    const auto v = s->core().video();
    std::vector<std::uint32_t> px;
    for (int y = 0; y < v.height; ++y) {
      const auto row = v.row(y);
      px.insert(px.end(), row.begin(), row.end());
    }
    return px;
  };
  const auto menu = frame();
  press(*s, "Snapshot Button");
  run(*s, 100);
  const auto monitor = frame();
  CHECK(monitor != menu);
  CHECK(ink_in(*s, 60, 80) > 200);  // (its menu's lines, on the cyan paper)
  press(*s, "Key 0");
  run(*s, 100);
  CHECK(frame() == menu);
}

TEST_CASE("Scorpion ZS-256 is deterministic across savestates", "[zx][scorpion][determinism][local]") {
  if (!have_rom()) {
    SKIP("the Scorpion ROM is not in tests/data/local/firmware/zxspectrum");
  }
  const auto report = host::verify_determinism(zx(), sync_settings(), 300, 7, options());
  INFO(report.check << ": " << report.detail);
  CHECK(report.passed);
}

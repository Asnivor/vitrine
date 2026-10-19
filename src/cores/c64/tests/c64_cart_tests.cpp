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

#include <cstring>
#include <filesystem>
#include <memory>
#include <string>

namespace {

using namespace vitrine;

std::unique_ptr<host::Session> boot() {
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
  for (std::size_t i = 0; i < slots.size(); ++i) {
    if (slots[i].id == "cartridge") {
      return i;
    }
  }
  FAIL("no cartridge slot");
  return 0;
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

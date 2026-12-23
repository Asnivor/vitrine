// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The MAX Machine (docs/c64.md): its map, with nothing past 2K of RAM but the cartridge; MAX BASIC's RAM; the MultiMAX's
// banks. The cartridges themselves are local only (tests/data/local/c64/max), and those tests skip without them.

#include "cores/registry.h"
#include "emu/services.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/c64/max";
constexpr std::size_t kRomBytes = 0x2000;

const emu::CoreFactory& c64() {
  const auto* factory = cores::find_core("c64");
  REQUIRE(factory != nullptr);
  return *factory;
}

emu::SettingsValues max_sync() {
  emu::SettingsValues sync(c64().sync_schema());
  sync.set("model", std::string("MaxMachine"));
  return sync;
}

// (no firmware: it has none)
std::unique_ptr<host::Session> boot() {
  emu::SettingsValues settings(c64().settings_schema());
  settings.set("signal", std::string("Clean"));
  return std::make_unique<host::Session>(c64(), max_sync(), settings, host::SessionOptions{});
}

void run(host::Session& session, int frames) {
  const auto idle = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(idle);
  }
}

void press(host::Session& session, std::initializer_list<const char*> names) {
  auto input = session.make_input();
  for (const auto* name : names) {
    const auto button = session.controller().find_button(name);
    INFO(name);
    REQUIRE(button.has_value());
    input.set_pressed(*button, true);
  }
  for (int i = 0; i < 4; ++i) {
    session.run_frame(input);
  }
  run(session, 6);
}

std::size_t cartridge_slot(host::Session& session) {
  const auto slots = session.core().service<emu::MediaBay>()->slots();
  std::size_t index = 0;
  while (index < slots.size() && slots[index].id != "cartridge") {
    ++index;
  }
  REQUIRE(index < slots.size());
  return index;
}

std::uint8_t peek(host::Session& session, const char* domain, std::uint64_t address) {
  const auto* memory = session.core().service<emu::MemoryDomains>()->find(domain);
  REQUIRE(memory != nullptr);
  return memory->peek(address);
}

// An 8K ROM for $E000 that starts with `code`, its three vectors at it.
std::vector<std::uint8_t> top_rom(const std::vector<std::uint8_t>& code) {
  std::vector<std::uint8_t> rom(kRomBytes, 0xEA);
  std::copy(code.begin(), code.end(), rom.begin());
  for (const std::size_t vector : {0x1FFAU, 0x1FFCU, 0x1FFEU}) {
    rom[vector] = 0x00;
    rom[vector + 1] = 0xE0;
  }
  return rom;
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}

// The text screen, read as screen codes.
std::string screen_text(host::Session& session) {
  std::string out;
  for (std::uint64_t at = 0; at < 1000; ++at) {
    const auto code = static_cast<std::uint8_t>(peek(session, "Main RAM", 0x0400 + at) & 0x7F);
    out += code == 0 ? '@' : code < 27 ? static_cast<char>('A' + code - 1) : code >= 32 && code < 64 ? static_cast<char>(code) : '?';
    if (at % 40 == 39) {
      out += '\n';
    }
  }
  return out;
}

std::size_t colours(host::Session& session) {
  const auto view = session.core().video();
  std::set<std::uint32_t> found;
  for (int y = 0; y < view.height; ++y) {
    const auto row = view.row(y);
    found.insert(row.begin(), row.end());
  }
  return found.size();
}

// The dots that differ from the picture's first one, the border's colour.
int lit_dots(host::Session& session) {
  const auto view = session.core().video();
  const auto border = view.row(0)[0];
  int lit = 0;
  for (int y = 0; y < view.height; ++y) {
    for (const auto dot : view.row(y)) {
      lit += dot != border ? 1 : 0;
    }
  }
  return lit;
}

} // namespace

TEST_CASE("C64 MAX Machine: its memory map", "[c64][max]") {
  auto session = boot();
  const auto rate = session->core().refresh_rate();
  const double hz = static_cast<double>(rate.num) / static_cast<double>(rate.den);
  CHECK(hz > 60.9);  // 64 cycles by 262 lines
  CHECK(hz < 61.1);
  // SEI : LDA #$5A : STA $0800 : STA $07FF : STA $DD00 : STA $D800 : LDA $D800 : AND #$0F : STA $0400 : LDA $0800 :
  // CMP #$5A : BEQ +5 : LDA #$01 : STA $0401 : JMP *
  session->insert_media(cartridge_slot(*session),
                        top_rom({0x78, 0xA9, 0x5A, 0x8D, 0x00, 0x08, 0x8D, 0xFF, 0x07, 0x8D, 0x00, 0xDD, 0x8D,
                                 0x00, 0xD8, 0xAD, 0x00, 0xD8, 0x29, 0x0F, 0x8D, 0x00, 0x04, 0xAD, 0x00, 0x08,
                                 0xC9, 0x5A, 0xF0, 0x05, 0xA9, 0x01, 0x8D, 0x01, 0x04, 0x4C, 0x23, 0xE0}),
                        "map.bin");
  run(*session, 5);
  CHECK(peek(*session, "Main RAM", 0x07FF) == 0x5A);
  CHECK(peek(*session, "Main RAM", 0x0400) == 0x0A);
  CHECK(peek(*session, "Main RAM", 0x0401) == 0x01);       // $0800 isn't there to read
  CHECK(peek(*session, "Cartridge RAM", 0x0000) == 0xFF);  // nor to write

  // an 8K cartridge for the C64 is refused
  const auto slot = cartridge_slot(*session);
  std::vector<std::uint8_t> crt(0x40, 0);
  constexpr std::string_view kMagic = "C64 CARTRIDGE   ";
  std::copy(kMagic.begin(), kMagic.end(), crt.begin());
  crt[0x13] = 0x40;
  crt[0x19] = 1;
  crt.insert(crt.end(), {'C', 'H', 'I', 'P', 0, 0, 0x20, 0x10, 0, 0, 0, 0, 0x80, 0, 0x20, 0});
  crt.resize(crt.size() + kRomBytes, 0xEA);
  CHECK_THROWS(session->insert_media(slot, crt, "c64.crt"));
}

// The MultiMAX: a write to $0800 picks one of 64 banks, and once one other than the menu's is in, RAM is there instead.
TEST_CASE("C64 MAX Machine: the MultiMAX's banks and RAM", "[c64][max]") {
  constexpr std::size_t kBankBytes = 0x4000;
  std::vector<std::uint8_t> image(64 * kBankBytes, 0xFF);
  // in every bank: LDA #$09 : STA $0800 : LDA $8000 : STA $0400 : LDA #$77 : STA $0812 : LDA $0812 : STA $0401 : JMP *
  const auto rom = top_rom({0xA9, 0x09, 0x8D, 0x00, 0x08, 0xAD, 0x00, 0x80, 0x8D, 0x00, 0x04, 0xA9,
                            0x77, 0x8D, 0x12, 0x08, 0xAD, 0x12, 0x08, 0x8D, 0x01, 0x04, 0x4C, 0x16, 0xE0});
  for (std::size_t bank = 0; bank < 64; ++bank) {
    const auto at = image.begin() + static_cast<std::ptrdiff_t>(bank * kBankBytes);
    *at = static_cast<std::uint8_t>(bank);
    std::copy(rom.begin(), rom.end(), at + static_cast<std::ptrdiff_t>(kRomBytes));
  }
  auto session = boot();
  session->insert_media(cartridge_slot(*session), image, "multimax.bin");
  run(*session, 5);
  CHECK(peek(*session, "Main RAM", 0x0400) == 9);
  CHECK(peek(*session, "Main RAM", 0x0401) == 0x77);
  const auto saved = session->save_state();
  session->load_state(saved);
  CHECK(session->core().service<emu::CartridgeInfo>()->cartridge_live().values[0].value == "9");
  CHECK(peek(*session, "Cartridge RAM", 0x0012) == 0x77);
}

TEST_CASE("C64 MAX Machine: MAX BASIC and its RAM (local)", "[c64][max][local]") {
  auto low = read_file(kLocal / "raw/basic__901230-01");
  const auto high = read_file(kLocal / "raw/basic__901231-01");
  if (low.size() != kRomBytes || high.size() != kRomBytes) {
    SKIP("MAX BASIC is local only (tests/data/local/c64/max/raw)");
  }
  low.insert(low.end(), high.begin(), high.end());
  auto session = boot();
  session->insert_media(cartridge_slot(*session), low, "max basic.bin");
  run(*session, 200);
  INFO(screen_text(*session));
  CHECK(screen_text(*session).find("READY.") != std::string::npos);
  CHECK(screen_text(*session).find("2047") != std::string::npos); // BASIC bytes free
  // ?6*7
  for (const auto& keys : {std::initializer_list<const char*>{"Key Left Shift", "Key Slash"},
                           {"Key 6"},
                           {"Key Asterisk"},
                           {"Key 7"},
                           {"Key Return"}}) {
    press(*session, keys);
  }
  run(*session, 20);
  INFO(screen_text(*session));
  CHECK(screen_text(*session).find("\n 42") != std::string::npos);
}

TEST_CASE("C64 MAX Machine: cartridges start (local)", "[c64][max][local]") {
  int started = 0;
  for (const char* name :
       {"omegrace__omegar.bin", "radarrr__radarrr.bin", "clowns__clowns.bin", "wow__wizard_of_wor_(japan)_(v02)_(max).bin",
        "lemans__901291-01.u1", "kickman__325362-02.u1", "musicm__musicm.bin", "multimax__multimax.bin"}) {
    const auto image = read_file(kLocal / "raw" / name);
    if (image.empty()) {
      continue;
    }
    INFO(name);
    auto session = boot();
    session->insert_media(cartridge_slot(*session), image, name);
    run(*session, 300);
    if (std::string_view(name).starts_with("omegrace")) {
      // Omega Race opens on its menu, seven lines of blue text on white in a character set of its own
      CHECK(colours(*session) == 2);
      CHECK(lit_dots(*session) > 2000);
      CHECK(lit_dots(*session) < 5000);
    } else {
      CHECK(colours(*session) >= 3);
    }
    ++started;
  }
  if (started == 0) {
    SKIP("the cartridges are local only (tests/data/local/c64/max/raw)");
  }
}

TEST_CASE("C64 MAX Machine: deterministic across savestates", "[c64][max][determinism]") {
  const auto report = host::verify_determinism(c64(), max_sync(), 200, 7, host::SessionOptions{});
  INFO(report.check << " at frame " << report.frame << ": " << report.detail);
  CHECK(report.passed);
}

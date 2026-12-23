// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Dragon 64's relatives (the Dragon 200 and 200-E, the Tano Dragon, the Professional) and the Color Computer's
// clones: each starts its own BASIC, and what is special to each works. The ROMs are local only
// (tests/data/local/firmware/dragon); without them these skip.

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <initializer_list>
#include <map>
#include <memory>
#include <ranges>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace vitrine;

std::filesystem::path firmware_dir() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "firmware" / "dragon";
}

bool have(std::initializer_list<const char*> files) {
  return std::ranges::all_of(files, [](const char* file) { return std::filesystem::exists(firmware_dir() / file); });
}

host::SessionOptions options() {
  const auto* factory = cores::find_core("dragon");
  static host::FirmwareManager firmware(firmware_dir(), std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions session_options;
  session_options.firmware = firmware.provider(factory->firmware());
  return session_options;
}

emu::SettingsValues sync_for(const std::string& model, const std::string& dos) {
  emu::SettingsValues sync(cores::find_core("dragon")->sync_schema());
  sync.set("model", model);
  sync.set("dos", dos);
  return sync;
}

std::unique_ptr<host::Session> boot(const std::string& model, const std::string& dos) {
  const auto* factory = cores::find_core("dragon");
  return std::make_unique<host::Session>(*factory, sync_for(model, dos), emu::SettingsValues(factory->settings_schema()),
                                         options());
}

void run(host::Session& session, int frames, const emu::InputFrame* input = nullptr) {
  const auto idle = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(input != nullptr ? *input : idle);
  }
}

void press(host::Session& session, const char* control) {
  auto input = session.make_input();
  const auto button = session.controller().find_button(control);
  REQUIRE(button.has_value());
  input.set_pressed(*button, true);
  run(session, 4, &input);
  run(session, 4);
}

emu::MemoryDomain& bus(host::Session& session) {
  auto* memory = session.core().service<emu::MemoryDomains>();
  REQUIRE(memory != nullptr);
  auto* domain = memory->find("System Bus");
  REQUIRE(domain != nullptr);
  return *domain;
}

// The text screen at &0400 as capitals and figures, whatever bits 6 and 7 make of them.
std::string screen(host::Session& session) {
  std::string text;
  for (std::uint64_t row = 0; row < 16; ++row) {
    for (std::uint64_t column = 0; column < 32; ++column) {
      const int code = bus(session).peek(0x0400 + row * 32 + column) & 0x3F;
      text.push_back(static_cast<char>(code < 0x20 ? code + 0x40 : code));
    }
    text.push_back('\n');
  }
  return text;
}

// How many of the picture's pixels change when the screen's top left cell goes from a space to `code`.
int pixels_of(host::Session& session, std::uint8_t code) {
  bus(session).poke(0x0400, 0x60);
  run(session, 2);
  const auto blank = session.core().video();
  const std::vector<std::uint32_t> before(blank.pixels,
                                          blank.pixels + static_cast<std::ptrdiff_t>(blank.pitch) * blank.height);
  bus(session).poke(0x0400, code);
  run(session, 2);
  const auto drawn = session.core().video();
  int changed = 0;
  for (std::size_t i = 0; i < before.size(); ++i) {
    changed += drawn.pixels[i] != before[i] ? 1 : 0;
  }
  return changed;
}

} // namespace

TEST_CASE("Dragon: the relatives and the clones start their own BASICs and disk systems (local)", "[dragon]") {
  struct Case {
    const char* model;
    const char* dos;
    const char* banner;
    std::initializer_list<const char*> roms;
    const char* prompt = "OK";
  };
  const Case cases[] = {
      {"Dragon200", "None", "16K BASIC INTERPRETER", {"alpha_ba.rom", "d64_2.rom"}},
      {"Dragon200", "DragonDOS", "DRAGONDOS 1.0", {"alpha_ba.rom", "d64_2.rom", "ddos10.rom"}},
      {"Dragon200E", "None", "BASIC V1.4", {"d200e_1.rom", "d200e_2.rom", "d200e_chars.rom"}},
      {"TanoDragon", "None", "16K BASIC INTERPRETER", {"alpha_ba.rom", "d64_2.rom"}},
      {"CP400", "None", "PROLOGICA 1984", {"cp400bas.rom"}},
      {"CP400", "RSDOS", "PROLOGICA BASIC DISCO", {"cp400bas.rom", "cp450dsk.rom"}},
      {"CP400II", "None", "PROLOGICA 1984", {"cp400bas.rom"}},
      {"MX1600", "None", "DYNACOM", {"mx1600bas.rom", "mx1600extbas.rom"}},
      {"MX1600", "RSDOS", "DISK EXTENDED COLOR BASIC 1.1", {"mx1600bas.rom", "mx1600extbas.rom", "disk11.rom"}},
      {"LZColor64", "None", "C O L O R  6 4", {"lzcolor64bas.rom", "lzcolor64extbas.rom"}},
      {"CD6809", "None", "CODIMEX", {"cd6809bas84.rom", "cd6809extbas84.rom"}},
      {"CD6809", "RSDOS", "DISK EXTENDED COLOR BASIC", {"cd6809bas84.rom", "cd6809extbas84.rom", "cd6809dsk.rom"}},
      {"MicroSep", "None", "CINVESTAV", {"ms1600.rom"}, ">>"},
  };
  int tried = 0;
  for (const auto& c : cases) {
    if (!have(c.roms)) {
      continue;
    }
    ++tried;
    INFO(c.model << " " << c.dos);
    auto session = boot(c.model, c.dos);
    run(*session, 200);
    const auto text = screen(*session);
    INFO(text);
    CHECK(text.find(c.banner) != std::string::npos);
    CHECK(text.find(c.prompt) != std::string::npos);
  }
  if (tried == 0) {
    SKIP("The relatives' ROMs are not in tests/data/local/firmware/dragon");
  }
}

TEST_CASE("Dragon: the Tano Dragon and the clones run at 60 Hz, the Spanish Dragons at 50 (local)", "[dragon]") {
  if (!have({"alpha_ba.rom", "d64_2.rom", "cp400bas.rom"})) {
    SKIP("The relatives' ROMs are not in tests/data/local/firmware/dragon");
  }
  CHECK(boot("TanoDragon", "None")->core().refresh_rate() == Rational{14'318'180, 238'944});
  CHECK(boot("CP400", "None")->core().refresh_rate() == Rational{14'318'180, 238'944});
  CHECK(boot("Dragon200", "None")->core().refresh_rate() == boot("Dragon200", "DragonDOS")->core().refresh_rate());
  CHECK(boot("Dragon200", "None")->core().refresh_rate() != Rational{14'318'180, 238'944});
}

TEST_CASE("Dragon: the 200-E draws lower case from its character ROM (local)", "[dragon]") {
  if (!have({"d200e_1.rom", "d200e_2.rom", "d200e_chars.rom", "alpha_ba.rom", "d64_2.rom"})) {
    SKIP("The Dragon 200-E's ROMs are not in tests/data/local/firmware/dragon");
  }
  // Code 1 is an inverse A on a Dragon 200 (most of its cell inked), and a small a on a 200-E.
  auto plain = boot("Dragon200", "None");
  run(*plain, 100);
  auto spanish = boot("Dragon200E", "None");
  run(*spanish, 100);
  const int inverse_a = pixels_of(*plain, 0x01);
  const int normal_a = pixels_of(*plain, 0x41);
  const int small_a = pixels_of(*spanish, 0x01);
  const int large_a = pixels_of(*spanish, 0x41);
  CHECK(inverse_a > 2 * normal_a);
  CHECK(small_a > 0);
  CHECK(small_a < 2 * normal_a);
  CHECK(large_a > 0);
  CHECK(small_a != large_a);
}

TEST_CASE("Dragon: the CP 400 Color II has four keys more than the CP 400 (local)", "[dragon]") {
  if (!have({"cp400bas.rom"})) {
    SKIP("The CP 400's ROM is not in tests/data/local/firmware/dragon");
  }
  const auto first = boot("CP400", "None");
  const auto second = boot("CP400II", "None");
  for (const char* key : {"Key CTRL", "Key PA1", "Key PA2", "Key PA3"}) {
    INFO(key);
    CHECK_FALSE(first->controller().find_button(key).has_value());
    CHECK(second->controller().find_button(key).has_value());
  }
}

TEST_CASE("Dragon: the Professional's boot ROM offers its disks or BASIC (local)", "[dragon]") {
  if (!have({"alpha_ba.rom", "alpha_bt_10.rom"})) {
    SKIP("The Dragon Professional's ROMs are not in tests/data/local/firmware/dragon");
  }
  auto session = boot("DragonPro", "None");
  run(*session, 100);
  // the menu is drawn, black on white, in the highest resolution
  const auto menu = session->core().video();
  const std::size_t dots = static_cast<std::size_t>(menu.pitch) * static_cast<std::size_t>(menu.height);
  std::map<std::uint32_t, std::size_t> colours;
  for (std::size_t i = 0; i < dots; ++i) {
    ++colours[menu.pixels[i]];
  }
  CHECK(std::ranges::max(colours | std::views::values) > dots * 7 / 10);
  CHECK(colours.size() <= 4);
  press(*session, "Key B");
  run(*session, 200);
  const auto text = screen(*session);
  INFO(text);
  CHECK(text.find("OK") != std::string::npos);
}

TEST_CASE("Dragon: the Professional's sound chip is heard when the multiplexer selects it (local)", "[dragon]") {
  if (!have({"alpha_ba.rom", "alpha_bt_10.rom"})) {
    SKIP("The Dragon Professional's ROMs are not in tests/data/local/firmware/dragon");
  }
  auto session = boot("DragonPro", "None");
  run(*session, 60);
  // PIA2 set up, the multiplexer on its fourth input (PIA0's CA2 and CB2 high) and enabled (PIA1's CB2), then a table
  // of registers and values written to the chip through PIA2: BDIR and BC1 for the register, BDIR for its value.
  std::vector<std::uint8_t> program = {
      0x1A, 0x50,                                                   // ORCC #&50
      0x4F, 0xB7, 0xFF, 0x25, 0xB7, 0xFF, 0x27,                     // CLRA : STA &FF25 : STA &FF27
      0x86, 0x07, 0xB7, 0xFF, 0x24, 0x86, 0xFF, 0xB7, 0xFF, 0x26,   // the ports' directions
      0x86, 0x04, 0xB7, 0xFF, 0x25, 0xB7, 0xFF, 0x27,               // and their data registers
      0x86, 0x3C, 0xB7, 0xFF, 0x01, 0xB7, 0xFF, 0x23,               // the multiplexer enabled,
      0x86, 0x3C, 0xB7, 0xFF, 0x03,                                 // on its fourth input
      0x8E, 0x41, 0x00,                                             // LDX #&4100
      0xA6, 0x80, 0x2B, 0x1C,                                       // LDA ,X+ : BMI to the end
      0xB7, 0xFF, 0x26, 0x86, 0x03, 0xB7, 0xFF, 0x24, 0x4F, 0xB7, 0xFF, 0x24,              // the register
      0xA6, 0x80, 0xB7, 0xFF, 0x26, 0x86, 0x01, 0xB7, 0xFF, 0x24, 0x4F, 0xB7, 0xFF, 0x24,  // its value
      0x20, 0xE0,                                                   // BRA to the next
      0x20, 0xFE,                                                   // BRA *
  };
  const std::vector<std::uint8_t> table = {0, 0x40, 1, 0x01, 7, 0x3E, 8, 0x0F, 0xFF};  // tone A at 195 Hz
  const auto play = [&] {
    for (std::size_t i = 0; i < program.size(); ++i) {
      bus(*session).poke(0x4000 + i, program[i]);
    }
    for (std::size_t i = 0; i < table.size(); ++i) {
      bus(*session).poke(0x4100 + i, table[i]);
    }
    REQUIRE(session->core().service<emu::Debuggable>()->set_register("PC", 0x4000));
    run(*session, 25);
    int crossings = 0;
    int last = 0;
    int peak = 0;
    for (int frame = 0; frame < 50; ++frame) {
      run(*session, 1);
      const auto samples = session->core().audio().samples;
      for (std::size_t i = 0; i < samples.size(); i += 2) {
        crossings += last < 0 && samples[i] >= 0 ? 1 : 0;
        last = samples[i];
        peak = std::max(peak, std::abs(last));
      }
    }
    return std::pair{crossings, peak};
  };
  const auto [crossings, peak] = play();
  // 1 MHz / 16 / 320 = 195.3 Hz; 50 frames are 0.98 s
  CHECK(crossings > 180);
  CHECK(crossings < 205);
  CHECK(peak > 1000);
  // with the multiplexer on the tape instead, the chip plays on unheard
  constexpr std::size_t kSecondSelect = 36;  // what goes into &FF03: PIA0's CB2 low
  program[kSecondSelect] = 0x34;
  session = boot("DragonPro", "None");
  run(*session, 60);
  CHECK(play().second < 100);
}

TEST_CASE("Dragon: the relatives replay deterministically from a savestate (local)", "[dragon]") {
  if (!have({"alpha_ba.rom", "alpha_bt_10.rom", "d64_2.rom", "d200e_1.rom", "d200e_2.rom", "d200e_chars.rom",
             "cp400bas.rom", "cp450dsk.rom", "ddos10.rom"})) {
    SKIP("The relatives' ROMs are not in tests/data/local/firmware/dragon");
  }
  struct Case {
    const char* model;
    const char* dos;
  };
  for (const auto& c : {Case{"Dragon200E", "DragonDOS"}, Case{"TanoDragon", "None"}, Case{"DragonPro", "None"},
                        Case{"CP400II", "RSDOS"}}) {
    INFO(c.model << " " << c.dos);
    const auto report =
        host::verify_determinism(*cores::find_core("dragon"), sync_for(c.model, c.dos), 200, 1, options());
    INFO(report.check << " at frame " << report.frame << ": " << report.detail);
    CHECK(report.passed);
  }
}

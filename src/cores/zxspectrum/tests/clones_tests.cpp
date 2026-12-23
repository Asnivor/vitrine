// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 48K clones: the TK90X and TK95, the Inves Spectrum+ and the Didaktik Gama (docs/zxspectrum.md, "The 48K clones").
// Their ROMs are local only (tests/data/local/firmware/zxspectrum/clones), so these skip without them.

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
constexpr std::array<const char*, 4> kModels = {"MicrodigitalTK90X", "MicrodigitalTK95", "InvesSpectrumPlus",
                                                "DidaktikGama"};
constexpr std::uint16_t kCode = 0x7000;    // where a test's machine code goes: below the Gama's banks
constexpr std::uint16_t kResults = 0x7100; // and what it found
constexpr int kBootFrames = 250;

const emu::CoreFactory& zx() {
  const auto* factory = cores::find_core("zxspectrum");
  REQUIRE(factory != nullptr);
  return *factory;
}

host::FirmwareManager& firmware() {
  static host::FirmwareManager manager(kLocal / "firmware", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  return manager;
}

bool have_firmware() {
  int found = 0;
  for (const auto& requirement : zx().firmware()) {
    if (requirement.id == "zx.romtk90x" || requirement.id == "zx.romtk95" || requirement.id == "zx.rominves" ||
        requirement.id == "zx.romdidaktikgama") {
      found += firmware().resolve(requirement).found() ? 1 : 0;
    }
  }
  return found == static_cast<int>(kModels.size());
}

host::SessionOptions options() {
  host::SessionOptions chosen;
  chosen.firmware = firmware().provider(zx().firmware());
  return chosen;
}

emu::SettingsValues sync_for(const std::string& model) {
  emu::SettingsValues sync(zx().sync_schema());
  sync.set("machine", model);
  return sync;
}

std::unique_ptr<host::Session> machine(const std::string& model, const char* television = "60Hz") {
  auto sync = sync_for(model);
  sync.set("tk_television", std::string(television));
  return std::make_unique<host::Session>(zx(), sync, emu::SettingsValues(zx().settings_schema()), options());
}

void run(host::Session& session, int frames) {
  const auto idle = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(idle);
  }
}

emu::InputFrame holding(host::Session& session, std::initializer_list<const char*> names) {
  auto input = session.make_input();
  for (const auto* name : names) {
    const auto button = session.controller().find_button(name);
    INFO(name);
    REQUIRE(button.has_value());
    input.set_pressed(*button, true);
  }
  return input;
}

void press(host::Session& session, std::initializer_list<const char*> names) {
  const auto input = holding(session, names);
  for (int i = 0; i < 4; ++i) {
    session.run_frame(input);
  }
  run(session, 8);
}

emu::MemoryDomain& domain(host::Session& session, std::string_view name) {
  auto* found = session.core().service<emu::MemoryDomains>()->find(name);
  INFO(name);
  REQUIRE(found != nullptr);
  return *found;
}

// Puts `code` at kCode and the CPU at its start, from the next instruction outside the ROM's interrupt routine.
void run_code(host::Session& session, const std::vector<std::uint8_t>& code) {
  auto& bus = domain(session, "System Bus");
  for (std::size_t i = 0; i < code.size(); ++i) {
    bus.poke(kCode + i, code[i]);
  }
  auto* hooks = session.core().service<emu::ExecHooks>();
  auto* debug = session.core().service<emu::Debuggable>();
  bool sent = false;
  hooks->set_exec_hook([&](std::uint64_t pc) {
    if (!sent && (pc < 0x0038 || pc > 0x0052)) {
      debug->set_register("SP", 0x7800);
      debug->set_register("PC", kCode);
      sent = true;
    }
  });
  run(session, 3);
  hooks->set_exec_hook({});
  CHECK(sent);
}

// The screen as 24 lines of characters, read with the ROM's font.
std::string screen_text(host::Session& session) {
  const auto& rom = domain(session, "ROM");
  const auto& ram = domain(session, "RAM - BANK 0 (Screen)");
  std::string out;
  for (int row = 0; row < 24; ++row) {
    std::string line;
    for (int column = 0; column < 32; ++column) {
      char found = '?';
      for (int glyph = 0; glyph < 96 && found == '?'; ++glyph) {
        bool same = true;
        for (int y = 0; y < 8 && same; ++y) {
          const auto address = static_cast<std::uint64_t>(((row & 0x18) << 8) | (y << 8) | ((row & 7) << 5) | column);
          same = rom.peek(static_cast<std::uint64_t>(0x3D00 + glyph * 8 + y)) == ram.peek(address);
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

std::uint32_t border_pixel(host::Session& session) { return session.core().video().row(4)[4] & 0x00FFFFFF; }

long energy(host::Session& session, int frames) {
  long total = 0;
  const auto idle = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(idle);
    for (const auto sample : session.core().audio().samples) {
      total += std::abs(static_cast<long>(sample));
    }
  }
  return total;
}

} // namespace

TEST_CASE("Spectrum clones: each starts and answers a typed line (local)", "[zx][clones][local]") {
  if (!have_firmware()) {
    SKIP("the clones' ROMs are local only (tests/data/local/firmware/zxspectrum/clones)");
  }
  struct Expected {
    const char* model;
    const char* television;
    int height;
    double refresh;
  };
  for (const auto& expected :
       {Expected{"MicrodigitalTK90X", "60Hz", 240, 59.92}, Expected{"MicrodigitalTK90X", "50Hz", 288, 50.32},
        Expected{"MicrodigitalTK95", "60Hz", 240, 59.92}, Expected{"InvesSpectrumPlus", "60Hz", 288, 49.86},
        Expected{"DidaktikGama", "60Hz", 288, 50.08}}) {
    INFO(expected.model << " " << expected.television);
    auto session = machine(expected.model, expected.television);
    run(*session, kBootFrames);
    const auto banner = screen_text(*session);
    CHECK(session->core().video().height == expected.height);
    const auto rate = session->core().refresh_rate();
    const double hz = static_cast<double>(rate.num) / static_cast<double>(rate.den);
    CHECK(hz > expected.refresh - 0.01);
    CHECK(hz < expected.refresh + 0.01);

    // PRINT 6*7
    for (const auto& keys : {std::initializer_list<const char*>{"Key P"},
                             {"Key 6"},
                             {"Key Symbol Shift", "Key B"},
                             {"Key 7"},
                             {"Key Return"}}) {
      press(*session, keys);
    }
    run(*session, 20);
    INFO("at the start:\n" << banner << "\nthen:\n" << screen_text(*session));
    // The TK ROMs keep their title on the first line; the others clear it, as Sinclair's does.
    auto answered = screen_text(*session);
    if (std::string_view(expected.model).starts_with("MicrodigitalTK")) {
      const auto title_end = answered.find('\n');
      CHECK(answered.substr(0, title_end).find("Color Computer") != std::string::npos);
      answered.erase(0, title_end + 1);
    }
    CHECK(answered.starts_with("42\n"));
  }
}

TEST_CASE("Spectrum clones: deterministic across savestates (local)", "[zx][clones][determinism][local]") {
  if (!have_firmware()) {
    SKIP("the clones' ROMs are local only");
  }
  for (const char* model : kModels) {
    INFO(model);
    const auto report = host::verify_determinism(zx(), sync_for(model), 300, 7, options());
    INFO(report.check << " at frame " << report.frame << ": " << report.detail);
    CHECK(report.passed);
  }
}

// C0 of the Gama's 8255 chooses the 32K at &8000.
TEST_CASE("Spectrum clones: the Didaktik Gama's two banks and its joystick (local)", "[zx][clones][local]") {
  if (!have_firmware()) {
    SKIP("the clones' ROMs are local only");
  }
  auto session = machine("DidaktikGama");
  run(*session, kBootFrames);
  // DI : LD A,&90 (A in, the rest out) : OUT (&7F),A : XOR A : OUT (&5F),A : LD A,&11 : LD (&8000),A : LD (&FFFF),A :
  // LD A,1 : OUT (&5F),A : LD A,&22 : LD (&8000),A : LD (&FFFF),A : XOR A : OUT (&5F),A : LD A,(&8000) : LD (&7100),A :
  // LD A,1 : OUT (&5F),A : LD A,(&FFFF) : LD (&7101),A : loop: IN A,(&1F) : LD (&7102),A : JR loop
  run_code(*session, {0xF3, 0x3E, 0x90, 0xD3, 0x7F, 0xAF, 0xD3, 0x5F, 0x3E, 0x11, 0x32, 0x00, 0x80, 0x32, 0xFF, 0xFF,
                      0x3E, 0x01, 0xD3, 0x5F, 0x3E, 0x22, 0x32, 0x00, 0x80, 0x32, 0xFF, 0xFF, 0xAF, 0xD3, 0x5F, 0x3A,
                      0x00, 0x80, 0x32, 0x00, 0x71, 0x3E, 0x01, 0xD3, 0x5F, 0x3A, 0xFF, 0xFF, 0x32, 0x01, 0x71, 0xDB,
                      0x1F, 0x32, 0x02, 0x71, 0x18, 0xF9});
  auto& bus = domain(*session, "System Bus");
  CHECK(bus.peek(kResults) == 0x11);
  CHECK(bus.peek(kResults + 1) == 0x22);
  CHECK(bus.peek(kResults + 2) == 0x00);
  CHECK(domain(*session, "RAM - BANK 1").peek(0) == 0x11);
  CHECK(domain(*session, "RAM - BANK 2").peek(0x3FFF) == 0x11);
  CHECK(domain(*session, "RAM - BANK 3 (second 8000-BFFF)").peek(0) == 0x22);
  CHECK(domain(*session, "RAM - BANK 4 (second C000-FFFF)").peek(0x3FFF) == 0x22);
  session->run_frame(holding(*session, {"P1 Right", "P1 Button"}));
  session->run_frame(holding(*session, {"P1 Right", "P1 Button"}));
  CHECK(bus.peek(kResults + 2) == 0x11);

  // and the bank paged in is in the state
  const auto saved = session->save_state();
  bus.poke(0x8000, 0x33);
  session->load_state(saved);
  CHECK(bus.peek(0x8000) == 0x22);
}

// The RAM under the Inves's ROM, at an even port's address, masks what is sent to the ULA: POKE 254,0 silences it.
TEST_CASE("Spectrum clones: the Inves's gate array (local)", "[zx][clones][local]") {
  if (!have_firmware()) {
    SKIP("the clones' ROMs are local only");
  }
  auto session = machine("InvesSpectrumPlus");
  run(*session, kBootFrames);
  auto& hidden = domain(*session, "RAM - Under the ROM");
  CHECK(hidden.peek(0x00FE) == 0xFF);
  // DI : loop: LD A,&12 (red, EAR) : LD BC,&00FE : OUT (C),A : LD A,2 : OUT (C),A : JR loop
  const std::vector<std::uint8_t> tone = {0xF3, 0x3E, 0x12, 0x01, 0xFE, 0x00, 0xED, 0x79,
                                          0x3E, 0x02, 0xED, 0x79, 0x18, 0xF3};
  run_code(*session, tone);
  CHECK(border_pixel(*session) == 0xD70000);
  const long loud = energy(*session, 25);

  // LD A,0 : LD (&00FE),A first: the ROM is still read there, and the border goes black
  const auto rom_byte = domain(*session, "System Bus").peek(0x00FE);
  std::vector<std::uint8_t> silenced = {0x3E, 0x00, 0x32, 0xFE, 0x00};
  silenced.insert(silenced.end(), tone.begin(), tone.end());
  run_code(*session, silenced);
  CHECK(hidden.peek(0x00FE) == 0x00);
  CHECK(domain(*session, "System Bus").peek(0x00FE) == rom_byte);
  run(*session, 25);
  const long silent = energy(*session, 25);
  INFO("loud " << loud << ", silent " << silent);
  CHECK(silent * 20 < loud);

  // Accepting an interrupt writes &FF where I and R point: 128 bytes of page &60, over 128 interrupts and more.
  auto& bus = domain(*session, "System Bus");
  for (int i = 0; i < 0x100; ++i) {
    bus.poke(static_cast<std::uint64_t>(0x6000 + i), 0x00);
  }
  // LD A,&60 : LD I,A : IM 1 : EI : loop: HALT : JR loop
  run_code(*session, {0x3E, 0x60, 0xED, 0x47, 0xED, 0x56, 0xFB, 0x76, 0x18, 0xFD});
  run(*session, 5);
  int struck = 0;
  for (int i = 0; i < 0x100; ++i) {
    struck += bus.peek(static_cast<std::uint64_t>(0x6000 + i)) == 0xFF ? 1 : 0;
  }
  CHECK(struck > 0);
  CHECK(struck <= 8);
}

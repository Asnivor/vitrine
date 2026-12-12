// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

std::unique_ptr<host::Session> boot(const std::string& model, bool ulaplus) {
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", model);
  sync.set("ulaplus", ulaplus);
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  return std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), o);
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

// Sets palette entry 8 (the first table's PAPER 0, so BORDER 0) to bright green, turns the palette on,
// reads back the register, the mode and entry 8 into &9000-&9002, sets BORDER 0 and waits.
const std::vector<std::uint8_t> kProgram = {
    0xF3,                    // DI
    0x01, 0x3B, 0xBF,        // LD BC,&BF3B
    0x3E, 0x08, 0xED, 0x79,  // LD A,8 : OUT (C),A    the register: palette entry 8
    0x06, 0xFF,              // LD B,&FF
    0x3E, 0xE0, 0xED, 0x79,  // LD A,&E0 : OUT (C),A  GGGRRRBB: green 7
    0x06, 0xBF,              // LD B,&BF
    0x3E, 0x40, 0xED, 0x79,  // LD A,&40 : OUT (C),A  the register: the mode group
    0x06, 0xFF,              // LD B,&FF
    0x3E, 0x01, 0xED, 0x79,  // LD A,1 : OUT (C),A    the palette on
    0x06, 0xBF, 0xED, 0x78,  // LD B,&BF : IN A,(C)
    0x32, 0x00, 0x90,        // LD (&9000),A          the register (&40)
    0x06, 0xFF, 0xED, 0x78,  // LD B,&FF : IN A,(C)
    0x32, 0x01, 0x90,        // LD (&9001),A          the mode (1)
    0x06, 0xBF,              // LD B,&BF
    0x3E, 0x08, 0xED, 0x79,  // LD A,8 : OUT (C),A
    0x06, 0xFF, 0xED, 0x78,  // LD B,&FF : IN A,(C)
    0x32, 0x02, 0x90,        // LD (&9002),A          entry 8 (&E0)
    0xAF, 0xD3, 0xFE,        // XOR A : OUT (&FE),A   BORDER 0
    0x18, 0xFE,              // JR $
};

struct Result {
  std::uint8_t reg, mode, entry;
  std::uint32_t border;
};

Result run_program(const std::string& model, bool ulaplus) {
  auto s = boot(model, ulaplus);
  run(*s, 300);  // to BASIC (the 48K tests and clears its RAM first)
  auto* domains = s->core().service<emu::MemoryDomains>();
  auto* debug = s->core().service<emu::Debuggable>();
  REQUIRE(domains != nullptr);
  REQUIRE(debug != nullptr);
  auto* bus = domains->find("System Bus");
  REQUIRE(bus != nullptr);
  for (std::size_t i = 0; i < kProgram.size(); ++i) {
    bus->poke(0x8000 + i, kProgram[i]);
  }
  REQUIRE(debug->set_register("PC", 0x8000));
  run(*s, 4);
  const auto v = s->core().video();
  return {bus->peek(0x9000), bus->peek(0x9001), bus->peek(0x9002), v.row(0)[0]};
}

} // namespace

TEST_CASE("ULAplus: the palette and mode ports, read back, and the border drawn from entry 8", "[zx][ulaplus]") {
  for (const char* model : {"ZXSpectrum48", "ZXSpectrum128", "ZXSpectrum128Plus3"}) {
    INFO(model);
    const auto on = run_program(model, true);
    CHECK(on.reg == 0x40);
    CHECK(on.mode == 0x01);
    CHECK(on.entry == 0xE0);
    // green 7, red 0, blue 0: each 3-bit level widened by repetition (111 -> 11111111)
    CHECK((on.border & 0xFFFFFF) == 0x00FF00);

    // without one, the ports are nothing and the border is the ULA's black
    const auto off = run_program(model, false);
    CHECK((off.border & 0xFFFFFF) == 0x000000);
  }
}

TEST_CASE("ULAplus: an RZX recorded with the palette on replays in its colours", "[zx][ulaplus][rzx]") {
  // the palette set and on before the recording starts: its snapshot (an SZX, with the PLTT block)
  // must bring it back
  auto rec = boot("ZXSpectrum128", true);
  run(*rec, 120);
  auto* bus = rec->core().service<emu::MemoryDomains>()->find("System Bus");
  for (std::size_t i = 0; i < kProgram.size(); ++i) {
    bus->poke(0x8000 + i, kProgram[i]);
  }
  REQUIRE(rec->core().service<emu::Debuggable>()->set_register("PC", 0x8000));
  run(*rec, 4);
  auto* r = rec->core().service<emu::InputRecording>();
  REQUIRE(r->start_recording());
  run(*rec, 60);
  const auto done = r->finish_recording();
  REQUIRE(done.error.empty());
  CHECK((rec->core().video().row(0)[0] & 0xFFFFFF) == 0x00FF00);

  auto play = boot("ZXSpectrum128", true);
  play->insert_media(play->core().service<emu::InputRecording>()->recording_slot(), done.file, "ulaplus.rzx");
  run(*play, 30);
  CHECK((play->core().video().row(0)[0] & 0xFFFFFF) == 0x00FF00);
  CHECK_FALSE(play->core().service<emu::InputRecording>()->playback().out_of_step);
}

namespace {

std::size_t slot_of(host::Session& s, std::string_view id) {
  const auto slots = s.core().service<emu::MediaBay>()->slots();
  const auto it = std::ranges::find_if(slots, [&](const emu::MediaSlot& m) { return m.id == id; });
  REQUIRE(it != slots.end());
  return static_cast<std::size_t>(it - slots.begin());
}

// a screen of PAPER 0 everywhere, and its palette with entry 8 (PAPER 0) bright green
std::vector<std::uint8_t> green_scr(bool palette) {
  std::vector<std::uint8_t> scr(6912, 0x00);
  if (palette) {
    scr.resize(6976, 0x00);
    scr[6912 + 8] = 0xE0;
  }
  return scr;
}

std::uint32_t centre(host::Session& s) {
  const auto v = s.core().video();
  return v.pixels[(v.height / 2) * v.pitch + v.width / 2] & 0xFFFFFF;
}

} // namespace

TEST_CASE("ULAplus: a .scr with a palette loads the screen and the palette", "[zx][ulaplus]") {
  auto s = boot("ZXSpectrum128", true);
  run(*s, 100);
  s->insert_media(slot_of(*s, "snapshot"), green_scr(true), "green.scr");
  run(*s, 2);
  auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
  CHECK(bus->peek(0x5800) == 0x00);
  const auto c = centre(*s);
  CHECK(((c >> 8) & 0xFF) > 0xC0);  // green
  CHECK((c & 0xFF) < 0x40);
  CHECK(((c >> 16) & 0xFF) < 0x40);
}

TEST_CASE("ULAplus: a .scr's palette is ignored without ULAplus; a plain .scr loads", "[zx][ulaplus]") {
  auto s = boot("ZXSpectrum48", false);
  run(*s, 100);
  s->insert_media(slot_of(*s, "snapshot"), green_scr(true), "green.scr");
  run(*s, 2);
  CHECK(centre(*s) == 0x000000);  // PAPER 0: black
  s->insert_media(slot_of(*s, "snapshot"), std::vector<std::uint8_t>(6912, 0x38), "white.scr");  // PAPER 7
  run(*s, 2);
  CHECK(centre(*s) != 0x000000);
  CHECK_THROWS(s->insert_media(slot_of(*s, "snapshot"), std::vector<std::uint8_t>(100, 0), "short.scr"));
}


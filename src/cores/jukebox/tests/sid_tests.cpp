// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// SID tunes in the jukebox, on a PSID built here: INIT gets the song in A, PLAY is called at the screen's rate (a
// VBI song) or at the CIA's 60 Hz (a CIA song), the songs are the slot's positions, and a state reloaded plays on
// the same. The C64 runs on the Open ROMs from the bundled firmware/.

#include "cores/jukebox/jukebox.h"
#include "cores/jukebox/sid_file.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <vector>

using namespace vitrine;

namespace {

// A PSID v2: load $1000, INIT $1000, PLAY $1003, three songs starting at the second, song 2 CIA-timed.
//   INIT: STA $C001 : LDA #0 : STA $C000 : a tone on voice 1 : RTS
//   PLAY: INC $C000 : RTS
std::vector<std::uint8_t> tune() {
  std::vector<std::uint8_t> f(0x7C, 0);
  std::memcpy(f.data(), "PSID", 4);
  f[5] = 2;     // version
  f[7] = 0x7C;  // data offset
  f[8] = 0x10;  // load $1000
  f[0x0A] = 0x10;  // init $1000
  f[0x0C] = 0x10;
  f[0x0D] = 0x03;  // play $1003
  f[0x0F] = 3;     // songs
  f[0x11] = 2;     // start song
  f[0x15] = 0x02;  // song 2: the CIA
  std::memcpy(f.data() + 0x16, "Counter", 7);
  std::memcpy(f.data() + 0x36, "Vitrine", 7);
  std::memcpy(f.data() + 0x56, "2026", 4);
  f[0x77] = 0x14;  // PAL, 6581
  const std::vector<std::uint8_t> code = {
      0x4C, 0x06, 0x10,                          // $1000 JMP init
      0x4C, 0x28, 0x10,                          // $1003 JMP play ($1028)
      0x8D, 0x01, 0xC0, 0xA9, 0x00, 0x8D, 0x00, 0xC0,  // $1006 STA $C001 : LDA #0 : STA $C000
      0xA9, 0x20, 0x8D, 0x01, 0xD4,              // freq hi
      0xA9, 0x0F, 0x8D, 0x18, 0xD4,              // volume
      0xA9, 0xF0, 0x8D, 0x06, 0xD4,              // sustain
      0xA9, 0x21, 0x8D, 0x04, 0xD4,              // sawtooth, gate
      0x60,                                      // RTS ($1024)
  };
  std::vector<std::uint8_t> body(0x30, 0xEA);
  std::copy(code.begin(), code.end(), body.begin());
  const std::vector<std::uint8_t> play = {0xEE, 0x00, 0xC0, 0x60};  // INC $C000 : RTS
  std::copy(play.begin(), play.end(), body.begin() + 0x28);
  f.insert(f.end(), body.begin(), body.end());
  return f;
}

std::unique_ptr<host::Session> player() {
  const auto& f = cores::jukebox_factory();
  static host::FirmwareManager fw(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "firmware" / "c64",
                                  std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f.firmware());
  return std::make_unique<host::Session>(f, emu::SettingsValues(f.sync_schema()), emu::SettingsValues(f.settings_schema()), o);
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

std::uint8_t peek(host::Session& s, std::uint16_t a) {
  return static_cast<std::uint8_t>(s.core().service<emu::MemoryDomains>()->find("C64 RAM")->peek(a));
}

} // namespace

TEST_CASE("SID files: the header", "[jukebox][sid]") {
  const auto t = cores::sid::parse_sid(tune());
  REQUIRE(t.has_value());
  CHECK(t->load == 0x1000);
  CHECK(t->init == 0x1000);
  CHECK(t->play == 0x1003);
  CHECK(t->songs == 3);
  CHECK(t->start_song == 2);
  CHECK_FALSE(t->cia_speed(1));
  CHECK(t->cia_speed(2));
  CHECK(t->name == "Counter");
  CHECK(t->author == "Vitrine");
  CHECK_FALSE(t->ntsc());
  CHECK_FALSE(t->mos8580());
  CHECK(t->data.size() == 0x30);
  CHECK_FALSE(cores::sid::looks_like_sid(std::vector<std::uint8_t>(0x7C, 0)));
}

TEST_CASE("SID music: INIT gets the song, PLAY runs at the screen's rate or the CIA's", "[jukebox][sid]") {
  auto s = player();
  s->insert_media(0, tune(), "counter.sid");
  // the start song: the second, CIA-timed (60 Hz)
  run(*s, 100);
  CHECK(peek(*s, 0xC001) == 1);
  const int cia = peek(*s, 0xC000);
  CHECK(cia >= 117);
  CHECK(cia <= 121);
  // the first: VBI-timed (a PAL screen's 50.12 Hz)
  s->seek_media(0, 0);
  run(*s, 100);
  CHECK(peek(*s, 0xC001) == 0);
  const int vbi = peek(*s, 0xC000);
  CHECK(vbi >= 98);
  CHECK(vbi <= 102);
  // and it sounds
  const auto audio = s->core().audio().samples;
  int peak = 0;
  for (const auto v : audio) {
    peak = std::max(peak, std::abs(static_cast<int>(v)));
  }
  CHECK(peak > 500);
}

TEST_CASE("SID music: a state reloaded plays on the same", "[jukebox][sid][determinism]") {
  auto s = player();
  s->insert_media(0, tune(), "counter.sid");
  run(*s, 30);
  const auto state = s->save_state();
  run(*s, 40);
  const auto a = peek(*s, 0xC000);
  const std::vector<std::int16_t> heard(s->core().audio().samples.begin(), s->core().audio().samples.end());
  s->load_state(state);
  run(*s, 40);
  CHECK(peek(*s, 0xC000) == a);
  const std::vector<std::int16_t> again(s->core().audio().samples.begin(), s->core().audio().samples.end());
  CHECK(heard == again);
}

// A 2SID tune (PSID v3, its second SID at $D420): the header gives the address, and the jukebox's C64 has a SID
// there, heard on the right while the first (silent here) is on the left. A v4 header's third SID is read too.
TEST_CASE("SID music: a 2SID tune's second SID, heard on the right", "[jukebox][sid]") {
  auto f = tune();
  f[5] = 3;        // version 3
  f[0x7A] = 0x42;  // the second SID at $D420
  // INIT's tone on the second SID: $D4xx becomes $D4xx + $20
  for (std::size_t i = 0x7C; i + 2 < f.size(); ++i) {
    if (f[i] == 0x8D && f[i + 2] == 0xD4) {
      f[i + 1] = static_cast<std::uint8_t>(f[i + 1] + 0x20);
    }
  }
  const auto parsed = cores::sid::parse_sid(f);
  REQUIRE(parsed.has_value());
  CHECK(parsed->extra_sid[0] == 0xD420);
  CHECK(parsed->extra_sid[1] == 0);
  CHECK(parsed->sids() == 2);

  auto s = player();
  s->insert_media(0, f, "two.sid");
  run(*s, 50);
  int left = 0, right = 0;
  int lmin = 0, lmax = 0, rmin = 0, rmax = 0;
  for (int frame = 0; frame < 10; ++frame) {
    run(*s, 1);
    const auto a = s->core().audio().samples;
    for (std::size_t i = 0; i + 1 < a.size(); i += 2) {
      lmin = std::min<int>(lmin, a[i]);
      lmax = std::max<int>(lmax, a[i]);
      rmin = std::min<int>(rmin, a[i + 1]);
      rmax = std::max<int>(rmax, a[i + 1]);
    }
  }
  left = lmax - lmin;
  right = rmax - rmin;
  CHECK(right > 2000);         // the sawtooth, on the second SID
  CHECK(left < right / 20);    // the first SID: silent

  // v4: a third SID's address; one equal to the second's, or odd, or out of range, means none
  f[5] = 4;
  f[0x7B] = 0xE0;  // $DE00
  const auto three = cores::sid::parse_sid(f);
  REQUIRE(three.has_value());
  CHECK(three->extra_sid[1] == 0xDE00);
  CHECK(three->sids() == 3);
  f[0x7B] = 0x43;
  CHECK(cores::sid::parse_sid(f)->extra_sid[1] == 0);
}

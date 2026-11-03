// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The SAM Coupé core: it boots ROM 3.1 (shipped in firmware/samcoupe) to SAM BASIC and polls the
// keyboard there; a run is deterministic; a savestate halfway carries on to the same frames.

#include "cores/registry.h"
#include "host/firmware/firmware_manager.h"
#include "emu/services.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <cstdio>
#include <set>
#include <string>
#include <array>
#include <vector>

using namespace vitrine;

namespace {

std::unique_ptr<host::Session> boot(const std::string& machine = "Coupe512",
                                    std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  const auto* f = cores::find_core("samcoupe");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", machine);
  for (const auto& [k, v] : settings) {
    sync.set_from_string(k, v);
  }
  return std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), o);
}

// The frame from which the machine reads its keyboard every frame (SAM BASIC is waiting), or -1.
int frames_to_basic(host::Session& s, int limit) {
  const auto idle = s.make_input();
  int polled_run = 0;
  for (int frame = 0; frame < limit; ++frame) {
    s.run_frame(idle);
    polled_run = s.core().counters().is_lag ? 0 : polled_run + 1;
    if (polled_run >= 50) {
      return frame - 49;
    }
  }
  return -1;
}

} // namespace

TEST_CASE("SAM Coupe: ROM 3.1 boots to SAM BASIC on each model", "[samcoupe]") {
  for (const char* model : {"Coupe256", "Coupe512", "Elite"}) {
    INFO(model);
    auto s = boot(model);
    const int frame = frames_to_basic(*s, 1500);
    CHECK(frame > 0);
  }
}

TEST_CASE("SAM Coupe: a savestate halfway carries on to the same frames", "[samcoupe]") {
  auto a = boot();
  const auto idle = a->make_input();
  for (int i = 0; i < 300; ++i) {
    a->run_frame(idle);
  }
  const auto state = a->save_state();
  for (int i = 0; i < 300; ++i) {
    a->run_frame(idle);
  }
  const auto expected = a->digest();

  auto b = boot();
  b->load_state(state);
  for (int i = 0; i < 300; ++i) {
    b->run_frame(idle);
  }
  CHECK(b->digest() == expected);
}

namespace {

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void press(host::Session& s, std::initializer_list<const char*> names, int frames = 4) {
  auto in = s.make_input();
  for (const auto* n : names) {
    for (std::size_t i = 0; i < s.controller().buttons().size(); ++i) {
      if (s.controller().buttons()[i].name == n) {
        in.set_pressed(i, true);
      }
    }
  }
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in);
  }
  const auto idle = s.make_input();
  for (int i = 0; i < 6; ++i) {
    s.run_frame(idle);
  }
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

int lit_pixels(host::Session& s) {
  const auto v = s.core().video();
  int n = 0;
  for (int y = 0; y < v.height; ++y) {
    for (const auto p : v.row(y)) {
      n += (p & 0x00FFFFFFu) != 0;
    }
  }
  return n;
}

const std::filesystem::path kTosec = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/samcoupe/tosec/x";

} // namespace

// F9 at the start-up screen goes to BASIC; F9 again boots drive 1 (the ROM loads the boot sector, the
// disk's own DOS and its AUTO file).
TEST_CASE("SAM Coupe: Manic Miner boots from disk (local)", "[samcoupe][local]") {
  const auto disk = kTosec / "Manic Miner (1992)(Revelation Software).dsk";
  if (!std::filesystem::exists(disk)) {
    SKIP("Manic Miner's disk is not in tests/data/local/samcoupe/tosec/x");
  }
  auto s = boot("Coupe512", {{"auto_boot", "false"}});  // (by hand)
  run(*s, 300);
  s->insert_media(0, read_file(disk), "manic.dsk");
  press(*s, {"Key F9"});
  run(*s, 150);
  press(*s, {"Key F9"});
  run(*s, 800);
  CHECK(lit_pixels(*s) > 50'000);  // the mode 4 title (75,000 lit; BASIC's screen a few hundred)
}

namespace {

// LOAD "" with a SAM tape, auto play on: the frames until the tape has played its first `blocks`
// blocks (the program, its header again, the code's header...), or -1 within `limit`.
int frames_to_load(const std::filesystem::path& tape, std::initializer_list<std::pair<const char*, const char*>> settings,
                   int blocks, int limit) {
  auto s = boot("Coupe512", settings);
  run(*s, 300);
  press(*s, {"Key Space"}, 3);
  run(*s, 60);
  s->insert_media(2, read_file(tape), "pop_demo.tap");
  for (const char* k : {"Key L", "Key O", "Key A", "Key D", "Key Space", "Key Quote", "Key Quote", "Key Return"}) {
    press(*s, {k}, 3);
  }
  const auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  const auto idle = s->make_input();
  for (int frame = 0; frame < limit; ++frame) {
    s->run_frame(idle);
    if (deck->current_block() >= blocks) {
      return frame;
    }
  }
  return -1;
}

const std::filesystem::path kPopDemo = kTosec / "pop_demo.tap";

} // namespace

// The Prince of Persia cover demo (a SAM tape, local). Auto play starts the deck at the ROM's loader.
TEST_CASE("SAM Coupe: a tape loads from LOAD \"\" with auto play (local)", "[samcoupe][tape][local]") {
  if (!std::filesystem::exists(kPopDemo)) {
    SKIP("the Prince of Persia demo tape is not in tests/data/local/samcoupe/tosec/x");
  }
  CHECK(frames_to_load(kPopDemo, {{"accelerate_loaders", "false"}}, 4, 2500) > 0);
}

// The ROM's edge loop skipped to each edge: the same blocks load, in a fraction of the frames.
TEST_CASE("SAM Coupe: loader acceleration loads a tape much sooner (local)", "[samcoupe][tape][local]") {
  if (!std::filesystem::exists(kPopDemo)) {
    SKIP("the Prince of Persia demo tape is not in tests/data/local/samcoupe/tosec/x");
  }
  const int real = frames_to_load(kPopDemo, {{"accelerate_loaders", "false"}}, 4, 2500);
  const int fast = frames_to_load(kPopDemo, {{"accelerate_loaders", "true"}}, 4, 2500);
  INFO("real time " << real << " frames, accelerated " << fast);
  REQUIRE(real > 0);
  REQUIRE(fast > 0);
  CHECK(fast * 3 < real);
}

// Flash loading: the blocks the ROM asks for go straight into memory, the tape stopped.
TEST_CASE("SAM Coupe: flash loading takes the ROM's blocks at once (local)", "[samcoupe][tape][local]") {
  if (!std::filesystem::exists(kPopDemo)) {
    SKIP("the Prince of Persia demo tape is not in tests/data/local/samcoupe/tosec/x");
  }
  const int fast = frames_to_load(kPopDemo, {{"accelerate_loaders", "false"}, {"flash_load", "true"}}, 4, 2500);
  INFO("flash loaded in " << fast << " frames");
  CHECK(fast >= 0);
  CHECK(fast < 100);
}

namespace {

// Manic Miner, put in at frame `insert` with no keys pressed: true if it booted to its mode 4 title
// (the drive's head stepped to the boot track, and the title is up: 75,000 lit; the start-up
// screen's stripes light 100,000, BASIC's screen a few hundred).
bool boots_by_itself(std::initializer_list<std::pair<const char*, const char*>> settings, int insert, int frames) {
  auto s = boot("Coupe512", settings);
  run(*s, insert);
  s->insert_media(0, read_file(kTosec / "Manic Miner (1992)(Revelation Software).dsk"), "manic.dsk");
  run(*s, frames);
  const auto* drives = s->core().service<emu::DriveActivity>();
  REQUIRE(drives != nullptr);
  const int lit = lit_pixels(*s);
  return drives->drives()[0].steps > 0 && lit > 50'000 && lit < 90'000;
}

} // namespace

// Auto-boot: a disk put in at the start-up screen (or there from power-on) boots by itself.
TEST_CASE("SAM Coupe: a disk in drive 1 at the start-up screen boots by itself (local)", "[samcoupe][local]") {
  if (!std::filesystem::exists(kTosec / "Manic Miner (1992)(Revelation Software).dsk")) {
    SKIP("Manic Miner's disk is not in tests/data/local/samcoupe/tosec/x");
  }
  CHECK(boots_by_itself({}, 300, 1000));                         // put in at the start-up screen
  CHECK(boots_by_itself({}, 0, 1300));                           // there at power-on
  CHECK_FALSE(boots_by_itself({{"auto_boot", "false"}}, 300, 1000));  // off: it waits for F9
}


// An SBT file boots by itself: its code, at &8009 once the ROM has loaded its first sector to &8000
// and found "BOOT" at &8100, turns the border red and stays there.
TEST_CASE("SAM Coupe: an SBT file boots and runs its code", "[samcoupe]") {
  std::vector<std::uint8_t> sbt(0x100, 0);
  const std::uint8_t code[] = {0xF3, 0x3E, 0x02, 0xD3, 0xFE, 0x18, 0xFE};  // DI : LD A,2 : OUT (&FE),A : JR $
  std::copy(std::begin(code), std::end(code), sbt.begin());
  const char sig[] = "BOOT";
  std::copy(sig, sig + 4, sbt.begin() + 0xF7);
  auto s = boot();
  run(*s, 300);
  s->insert_media(0, sbt, "red.sbt");
  run(*s, 600);
  const auto v = s->core().video();
  const auto corner = v.row(0)[0];
  const int r = (corner >> 16) & 0xFF, g = (corner >> 8) & 0xFF, b = corner & 0xFF;
  INFO("border " << r << "," << g << "," << b);
  CHECK(r > 100);
  CHECK(g < 60);
  CHECK(b < 60);
}

// A stereo DAC (EDdac, SAMdac) on printer port 1: a sample player alternates the left and right bytes, the strobe
// choosing the channel. Here the left plays a square wave and the right holds the middle: the sound is in the left
// alone. With no DAC set the same program is silent; a mono DAC on the port sounds in both.
TEST_CASE("SAM Coupe: a DAC on the printer port plays samples", "[samcoupe]") {
  std::vector<std::uint8_t> sbt(0x100, 0);
  const std::uint8_t code[] = {
      0xF3,                                                        // DI
      0x3E, 0xFF, 0xD3, 0xE8, 0x3E, 0x01, 0xD3, 0xE9,              // loop: left &FF (strobe set)
      0x3E, 0x80, 0xD3, 0xE8, 0xAF, 0xD3, 0xE9, 0x06, 0x00, 0x10, 0xFE,  // right &80 (strobe clear); a wait
      0x3E, 0x00, 0xD3, 0xE8, 0x3E, 0x01, 0xD3, 0xE9,              // left &00
      0x3E, 0x80, 0xD3, 0xE8, 0xAF, 0xD3, 0xE9, 0x06, 0x00, 0x10, 0xFE,  // right &80; a wait
      0x18, 0xD8,                                                  // JR loop
  };
  static_assert(sizeof code == 41);
  std::copy(std::begin(code), std::end(code), sbt.begin());
  const char sig[] = "BOOT";
  std::copy(sig, sig + 4, sbt.begin() + 0xF7);
  const auto energy = [&](const char* port1) {
    const auto* f = cores::find_core("samcoupe");
    static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
    host::SessionOptions o;
    o.firmware = fw.provider(f->firmware());
    emu::SettingsValues settings(f->settings_schema());
    settings.set("parallel1", std::string(port1));
    settings.set("saa_volume", std::int64_t{0});
    settings.set("beeper_volume", std::int64_t{0});
    host::Session s(*f, emu::SettingsValues(f->sync_schema()), settings, o);
    run(s, 300);
    s.insert_media(0, sbt, "dac.sbt");
    run(s, 400);  // (booted and playing)
    long l = 0, r = 0;
    const auto idle = s.make_input();
    for (int i = 0; i < 25; ++i) {
      s.run_frame(idle);
      const auto a = s.core().audio().samples;
      for (std::size_t k = 0; k + 1 < a.size(); k += 2) {
        l += std::abs(a[k]);
        r += std::abs(a[k + 1]);
      }
    }
    return std::pair{l, r};
  };
  const auto [sl, sr] = energy("StereoDAC");
  INFO("stereo: left " << sl << ", right " << sr);
  CHECK(sl > 10'000'000);
  CHECK(sr * 100 < sl);
  const auto [nl, nr] = energy("None");
  INFO("none: " << nl << ", " << nr);
  CHECK(nl * 100 < sl);
  const auto [ml, mr] = energy("MonoDAC");
  INFO("mono: " << ml << ", " << mr);
  CHECK(ml > 1'000'000);  // (every byte: the right's &80s halve it, both sides alike)
  CHECK(mr == ml);
}

// SAMVox at &7C-&7F: a square wave written to &7D (its first left channel) sounds on the left alone.
TEST_CASE("SAM Coupe: SAMVox plays on its channel's side", "[samcoupe]") {
  std::vector<std::uint8_t> sbt(0x100, 0);
  const std::uint8_t code[] = {
      0xF3,                                    // DI
      0x3E, 0xFF, 0xD3, 0x7D,                  // loop: LD A,&FF : OUT (&7D),A
      0x06, 0x00, 0x10, 0xFE,                  // a wait
      0x3E, 0x00, 0xD3, 0x7D,                  // LD A,0 : OUT (&7D),A
      0x06, 0x00, 0x10, 0xFE,                  // a wait
      0x18, 0xEE,                              // JR loop
  };
  std::copy(std::begin(code), std::end(code), sbt.begin());
  const char sig[] = "BOOT";
  std::copy(sig, sig + 4, sbt.begin() + 0xF7);
  const auto* f = cores::find_core("samcoupe");
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues settings(f->settings_schema());
  settings.set("dac7c", std::string("SAMVox"));
  settings.set("saa_volume", std::int64_t{0});
  settings.set("beeper_volume", std::int64_t{0});
  host::Session s(*f, emu::SettingsValues(f->sync_schema()), settings, o);
  run(s, 300);
  s.insert_media(0, sbt, "vox.sbt");
  run(s, 400);
  long l = 0, r = 0;
  const auto idle = s.make_input();
  for (int i = 0; i < 25; ++i) {
    s.run_frame(idle);
    const auto a = s.core().audio().samples;
    for (std::size_t k = 0; k + 1 < a.size(); k += 2) {
      l += std::abs(a[k]);
      r += std::abs(a[k + 1]);
    }
  }
  INFO("left " << l << ", right " << r);
  CHECK(l > 10'000'000);
  CHECK(r * 100 < l);
}

// The SAMBUS clock, read as MasterDOS reads it: IN from &EF with the register in the port's top four bits. It
// starts at power on from 1990-01-01 00:00:00 and runs on the machine's time; a booted program shows the seconds'
// tens digit as the border's colour: 1 (blue) at 18 seconds, 2 (red) after 20. Without the clock the port reads &FF.
TEST_CASE("SAM Coupe: the SAMBUS clock counts the machine's seconds", "[samcoupe]") {
  std::vector<std::uint8_t> sbt(0x100, 0);
  const std::uint8_t code[] = {
      0xF3,              // DI
      0x01, 0xEF, 0x10,  // loop: LD BC,&10EF (register 1, the seconds' tens)
      0xED, 0x78,        // IN A,(C)
      0xE6, 0x07,        // AND 7
      0xD3, 0xFE,        // OUT (&FE),A: the border
      0x18, 0xF5,        // JR loop
  };
  std::copy(std::begin(code), std::end(code), sbt.begin());
  const char sig[] = "BOOT";
  std::copy(sig, sig + 4, sbt.begin() + 0xF7);
  const auto border = [](host::Session& s) {
    const auto corner = s.core().video().row(0)[0];
    return std::array<int, 3>{static_cast<int>((corner >> 16) & 0xFF), static_cast<int>((corner >> 8) & 0xFF),
                              static_cast<int>(corner & 0xFF)};
  };
  auto s = boot("Coupe512", {{"sambus_clock", "true"}});
  run(*s, 300);
  s->insert_media(0, sbt, "clock.sbt");
  run(*s, 600);  // 18 s from power on
  const auto blue = border(*s);
  INFO("at 18 s: " << blue[0] << "," << blue[1] << "," << blue[2]);
  CHECK(blue[2] > 100);
  CHECK(blue[0] < 60);
  run(*s, 200);  // 22 s
  const auto red = border(*s);
  INFO("at 22 s: " << red[0] << "," << red[1] << "," << red[2]);
  CHECK(red[0] > 100);
  CHECK(red[2] < 60);
}

// The Dallas clock: a booted program selects register 0 (the seconds, BCD) at &FEEF, reads it back and shows the
// tens digit as the border's colour: 1 (blue) at 18 seconds from power on, 2 (red) after 20.
TEST_CASE("SAM Coupe: the Dallas clock counts the machine's seconds", "[samcoupe]") {
  std::vector<std::uint8_t> sbt(0x100, 0);
  const std::uint8_t code[] = {
      0xF3,                    // DI
      0x01, 0xEF, 0xFE,        // loop: LD BC,&FEEF
      0xAF,                    // XOR A
      0xED, 0x79,              // OUT (C),A: register 0
      0xED, 0x78,              // IN A,(C)
      0x0F, 0x0F, 0x0F, 0x0F,  // RRCA x4: the tens
      0xE6, 0x07,              // AND 7
      0xD3, 0xFE,              // OUT (&FE),A: the border
      0x18, 0xEE,              // JR loop
  };
  std::copy(std::begin(code), std::end(code), sbt.begin());
  const char sig[] = "BOOT";
  std::copy(sig, sig + 4, sbt.begin() + 0xF7);
  const auto border = [](host::Session& s) {
    const auto corner = s.core().video().row(0)[0];
    return std::array<int, 3>{static_cast<int>((corner >> 16) & 0xFF), static_cast<int>((corner >> 8) & 0xFF),
                              static_cast<int>(corner & 0xFF)};
  };
  auto s = boot("Coupe512", {{"dallas_clock", "true"}});
  run(*s, 300);
  s->insert_media(0, sbt, "dallas.sbt");
  run(*s, 600);  // 18 s from power on
  const auto blue = border(*s);
  INFO("at 18 s: " << blue[0] << "," << blue[1] << "," << blue[2]);
  CHECK(blue[2] > 100);
  CHECK(blue[0] < 60);
  run(*s, 200);  // 22 s
  const auto red = border(*s);
  INFO("at 22 s: " << red[0] << "," << red[1] << "," << red[2]);
  CHECK(red[0] > 100);
  CHECK(red[2] < 60);
}

// The Quazar SID: a booted program writes the SID's registers through port &D4 (the register in the port's high
// byte) and holds a sawtooth note on voice 1. With the SID fitted it sounds; without it the port is nothing.
TEST_CASE("SAM Coupe: the Quazar SID plays a note", "[samcoupe]") {
  std::vector<std::uint8_t> sbt(0x100, 0);
  std::vector<std::uint8_t> code = {0xF3};  // DI
  // OUT (C),A with B the register and C &D4, for each register write
  const auto put = [&](int reg, int value) {
    for (const int b : {0x06, reg, 0x0E, 0xD4, 0x3E, value, 0xED, 0x79}) {  // LD B,r : LD C,&D4 : LD A,v : OUT (C),A
      code.push_back(static_cast<std::uint8_t>(b));
    }
  };
  put(0x18, 0x0F);  // full volume
  put(0x00, 0x00);
  put(0x01, 0x10);  // voice 1: about 250 Hz
  put(0x05, 0x00);  // attack 0, decay 0
  put(0x06, 0xF0);  // sustain 15
  put(0x04, 0x21);  // sawtooth, gate
  code.insert(code.end(), {0x18, 0xFE});  // JR $
  std::copy(code.begin(), code.end(), sbt.begin());
  const char sig[] = "BOOT";
  std::copy(sig, sig + 4, sbt.begin() + 0xF7);
  const auto energy = [&](const char* chip) {
    auto s = boot("Coupe512", {{"quazar_sid", chip}});
    run(*s, 300);
    s->insert_media(0, sbt, "sid.sbt");
    run(*s, 400);
    long total = 0;
    const auto idle = s->make_input();
    for (int i = 0; i < 25; ++i) {
      s->run_frame(idle);
      for (const auto v : s->core().audio().samples) {
        total += std::abs(v);
      }
    }
    return total;
  };
  const auto with = energy("Mos6581");
  const auto without = energy("None");
  INFO("SID: " << with << ", none: " << without);
  CHECK(with > 10'000'000);
  CHECK(without * 10 < with);
}

// Blue Alpha's VoiceBox (with the SP0256-AL2 ROM, local only): a booted program says "hello" over and over through
// &FF7F, waiting on the status's busy bit (bit 0) before each allophone, as SimCoupe's demo does. It speaks; the
// status reads the Blue Alpha signature; and a state saved at N/2 replays the same.
TEST_CASE("SAM Coupe: the VoiceBox speaks (local)", "[samcoupe][local]") {
  const auto local = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware";
  if (!std::filesystem::exists(local / "amstradcpc" / "sp0256-al2.bin")) {
    SKIP("the SP0256-AL2 ROM is local only");
  }
  const auto* f = cores::find_core("samcoupe");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(local, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  std::vector<std::uint8_t> sbt(0x100, 0);
  std::vector<std::uint8_t> code = {0xF3, 0x01, 0x7F, 0xFF};  // DI : LD BC,&FF7F
  for (const int allophone : {0x1B, 0x07, 0x2D, 0x0F, 0x35, 0x04}) {  // HH1 EH LL AX OW, a pause
    // wait: IN A,(C) : RRA : JR C,wait, then LD A,n : OUT (C),A
    code.insert(code.end(), {0xED, 0x78, 0x1F, 0x38, 0xFB, 0x3E, static_cast<std::uint8_t>(allophone), 0xED, 0x79});
  }
  code.push_back(0x18);  // JR to the first wait
  code.push_back(static_cast<std::uint8_t>(4 - static_cast<int>(code.size() + 1)));
  std::copy(code.begin(), code.end(), sbt.begin());
  const char sig[] = "BOOT";
  std::copy(sig, sig + 4, sbt.begin() + 0xF7);
  const auto energy = [&](bool fitted) {
    emu::SettingsValues sync(f->sync_schema());
    sync.set("voicebox", fitted);
    host::Session s(*f, sync, emu::SettingsValues(f->settings_schema()), o);
    run(s, 300);
    s.insert_media(0, sbt, "voice.sbt");
    run(s, 400);
    long total = 0;
    const auto idle = s.make_input();
    for (int i = 0; i < 50; ++i) {
      s.run_frame(idle);
      for (const auto v : s.core().audio().samples) {
        total += std::abs(v);
      }
    }
    return total;
  };
  const auto with = energy(true);
  const auto without = energy(false);
  INFO("VoiceBox: " << with << ", none: " << without);
  CHECK(with > 1'000'000);
  CHECK(without * 10 < with);
  emu::SettingsValues sync(f->sync_schema());
  sync.set("voicebox", true);
  const auto report = host::verify_determinism(*f, sync, 200, 1, o);
  INFO(report.check << " at frame " << report.frame << ": " << report.detail);
  CHECK(report.passed);
}

// A printer on port 1: a booted program prints "HI" and a return, waiting on BUSY (&E9 bit 0) before each byte and
// strobing it with bit 0 of &E9. The bytes reach the session's printer sink; without the printer the port reads as
// nothing plugged in (BUSY), so nothing is printed.
TEST_CASE("SAM Coupe: the printer prints to the session's sink", "[samcoupe]") {
  const auto* f = cores::find_core("samcoupe");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  std::vector<std::uint8_t> sbt(0x100, 0);
  std::vector<std::uint8_t> code = {0xF3};  // DI
  for (const std::uint8_t c : {'H', 'I', '\r'}) {
    // wait: IN A,(&E9) : RRA : JR C,wait; then the byte to &E8, and the strobe up and down
    code.insert(code.end(), {0xDB, 0xE9, 0x1F, 0x38, 0xFB, 0x3E, c, 0xD3, 0xE8, 0x3E, 0x01, 0xD3, 0xE9, 0xAF, 0xD3, 0xE9});
  }
  code.insert(code.end(), {0x18, 0xFE});  // JR $
  std::copy(code.begin(), code.end(), sbt.begin());
  const char sig[] = "BOOT";
  std::copy(sig, sig + 4, sbt.begin() + 0xF7);
  const auto printed = [&](bool fitted) {
    emu::SettingsValues sync(f->sync_schema());
    sync.set("printer", fitted);
    host::Session s(*f, sync, emu::SettingsValues(f->settings_schema()), o);
    CHECK(s.has_printer() == fitted);
    std::string out;
    s.set_printer_sink([&](std::span<const std::uint8_t> bytes) { out.append(bytes.begin(), bytes.end()); });
    run(s, 300);
    s.insert_media(0, sbt, "print.sbt");
    run(s, 400);
    return out;
  };
  CHECK(printed(true) == "HI\r");
  CHECK(printed(false).empty());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("printer", true);
  const auto report = host::verify_determinism(*f, sync, 200, 1, o);
  INFO(report.check << " at frame " << report.frame << ": " << report.detail);
  CHECK(report.passed);
}

// MIDI out (&FD): a byte goes out, and the ASIC holds TXFMST (LPEN bit 1) until 32 us after the MIDI-out interrupt
// (STATUS bit 4, low for 16 us near the byte's end); a byte written meanwhile is lost. The program sends &90, reads
// TXFMST, sends &11 (lost), waits for the interrupt to come and go, sends &22 (lost: TXFMST has 16 us to run), waits
// 416 T, and sends &3C plus the TXFMST bit it read (&3E). The session's sink gets &90 and &3E 417 us apart: the
// interrupt about 300 us after the first, its 16 us, then the loops (with the screen's contention).
TEST_CASE("SAM Coupe: MIDI out sends to the session's sink, timed by its interrupt", "[samcoupe][midi]") {
  const auto* f = cores::find_core("samcoupe");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  std::vector<std::uint8_t> sbt(0x100, 0);
  const std::vector<std::uint8_t> code = {
      0xF3,                                // DI
      0x3E, 0x90, 0xD3, 0xFD,              // OUT (&FD),&90
      0xDB, 0xF8, 0xE6, 0x02, 0x57,        // IN A,(&F8) : AND 2 : LD D,A
      0x3E, 0x11, 0xD3, 0xFD,              // OUT (&FD),&11 (lost)
      0xDB, 0xF9, 0xE6, 0x10, 0x20, 0xFA,  // wait for STATUS bit 4 low...
      0xDB, 0xF9, 0xE6, 0x10, 0x28, 0xFA,  // ...and high again
      0x3E, 0x22, 0xD3, 0xFD,              // OUT (&FD),&22 (lost)
      0x06, 0x20, 0x10, 0xFE,              // LD B,32 : DJNZ $
      0x7A, 0xC6, 0x3C, 0xD3, 0xFD,        // LD A,D : ADD A,&3C : OUT (&FD),A
      0x18, 0xFE,                          // JR $
  };
  std::copy(code.begin(), code.end(), sbt.begin());
  const char sig[] = "BOOT";
  std::copy(sig, sig + 4, sbt.begin() + 0xF7);
  host::Session s(*f, emu::SettingsValues(f->sync_schema()), emu::SettingsValues(f->settings_schema()), o);
  REQUIRE(s.has_midi_out());
  CHECK(!s.core().service<emu::MidiOut>()->record_midi());  // (the GUI's file: off unless asked for)
  std::vector<emu::MidiOut::Byte> sent;
  s.set_midi_sink([&](std::span<const emu::MidiOut::Byte> bytes) { sent.insert(sent.end(), bytes.begin(), bytes.end()); });
  run(s, 300);
  s.insert_media(0, sbt, "midi.sbt");
  run(s, 400);
  REQUIRE(sent.size() == 2);
  CHECK(sent[0].value == 0x90);
  CHECK(sent[1].value == 0x3E);
  const auto gap = sent[1].time_us - sent[0].time_us;
  INFO("gap " << gap << " us");
  CHECK(gap >= 400);
  CHECK(gap <= 440);
  const auto report = host::verify_determinism(*f, emu::SettingsValues(f->sync_schema()), 200, 1, o);
  CHECK(report.passed);
}

// The SAM with its add-ons fitted (the Quazar SID, the SAMBUS and Dallas clocks) saved at N/2 and reloaded runs the same.
TEST_CASE("SAM Coupe: determinism with the Quazar SID and the SAMBUS and Dallas clocks", "[samcoupe]") {
  const auto* f = cores::find_core("samcoupe");
  REQUIRE(f != nullptr);
  emu::SettingsValues sync(f->sync_schema());
  sync.set("quazar_sid", std::string("Csg8580"));
  sync.set("sambus_clock", true);
  sync.set("dallas_clock", true);
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  const auto report = host::verify_determinism(*f, sync, 200, 1, o);
  INFO(report.check << " at frame " << report.frame << ": " << report.detail);
  CHECK(report.passed);
}

// Lemmings from World of SAM's EDSK (local only): the disk TOSEC's SDF lacks a track of boots past the Psygnosis
// logo to the game's menu, a full-colour picture (where the SDF stops at "19 Loading error").
TEST_CASE("SAM Coupe: Lemmings boots to its menu from the EDSK (local)", "[samcoupe][local]") {
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/samcoupe/worldofsam/Lemmings.dsk";
  if (!std::filesystem::exists(path)) {
    SKIP("Lemmings.dsk is local only (tests/data/local/samcoupe/worldofsam)");
  }
  std::ifstream in(path, std::ios::binary);
  const std::vector<std::uint8_t> disk((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  auto s = boot();
  s->insert_media(0, disk, "Lemmings.dsk");
  run(*s, 2000);
  const auto v = s->core().video();
  std::set<std::uint32_t> colours;
  for (int y = 0; y < v.height; ++y) {
    for (int x = 0; x < v.width; ++x) {
      colours.insert(v.row(y)[x]);
    }
  }
  CHECK(colours.size() >= 12);  // the menu's picture (a text error screen has two or three)
}

// The disk panel: each drive's disk and its SAMDOS catalogue.
TEST_CASE("SAM Coupe: the disk panel lists a drive's files", "[samcoupe]") {
  auto s = boot();
  const auto* info = s->core().service<emu::DiskInfo>();
  REQUIRE(info != nullptr);
  CHECK(info->disk_drives() == 2);
  CHECK_FALSE(info->disk_report(0));
  s->insert_media(1, std::vector<std::uint8_t>(3000, 0x76), "halt.sbt");
  const auto report = info->disk_report(1);
  REQUIRE(report);
  CHECK(report->name == "halt.sbt");
  CHECK(report->filesystem == "SAMDOS");
  REQUIRE(report->files.size() == 1);
  CHECK(report->files[0].name == "autoExec");
  CHECK(report->files[0].detail == "CODE 32768,3000");
  CHECK_FALSE(info->disk_report(0));
}

// The plan's exit tests (docs/samcoupe.md): Batz'n'Ball (a SAD image) and the full Prince of Persia boot by
// themselves from drive 1 and reach their title screens, which light most of the screen (the start-up screen and
// BASIC's light a few hundred pixels).
TEST_CASE("SAM Coupe: Batz'n'Ball and Prince of Persia reach their title screens (local)", "[samcoupe][local]") {
  for (const char* name : {"Batz'n'Ball (1992)(Revelation).sad", "Prince of Persia (19xx)(Revelation).dsk"}) {
    const auto disk = kTosec / name;
    if (!std::filesystem::exists(disk)) {
      SKIP(std::string(name) + " is not in tests/data/local/samcoupe/tosec/x");
    }
    INFO(name);
    auto s = boot();
    run(*s, 300);
    s->insert_media(0, read_file(disk), name);
    run(*s, 3000);
    const int lit = lit_pixels(*s);
    INFO("lit " << lit);
    CHECK(lit > 15'000);  // (Batz'n'Ball's black title lights about 24,000, Prince of Persia's 79,000)
  }
}

// The start-up screen's golden digest (the plan's exit test): the SAM ROM's (3.1, bundled) screen 300 frames after power-on, video only.
// The SAM's picture is integer rendering, so it must be the same on MSVC, GCC and Clang; a change on one platform
// alone means something platform-dependent has reached the machine.
TEST_CASE("SAM Coupe: the start-up screen matches its golden", "[samcoupe][golden]") {
  auto s = boot();
  run(*s, 300);
  const auto d = s->digest();
  const auto hex = [](std::uint64_t v) {
    char b[17];
    std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(v));
    return std::string(b);
  };
  INFO("video " << hex(d.video));
  CHECK(hex(d.video) == "1717a6eae2a06669");
}

// The Atom Lite (local: its boot ROM, and sam.speccy.cz's AL+ demo collection, an HDF): the SAM boots from the card
// through the boot ROM to the collection's menu, and "A" loads Slow Motion from it, a full-colour picture.
TEST_CASE("SAM Coupe: the Atom Lite boots its card and loads a demo from it (local)", "[samcoupe][local]") {
  const auto local = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
  const auto hdf = local / "samcoupe/hdd/x/sc-demos_collection_2014-11_atomlite/sc-demos_collection_2014-11_atomlite.hdf";
  if (!std::filesystem::exists(local / "firmware/samcoupe/atomlite.rom") || !std::filesystem::exists(hdf)) {
    SKIP("the Atom Lite boot ROM and the demo collection are local only (tests/data/local/samcoupe/hdd)");
  }
  const auto* f = cores::find_core("samcoupe");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(local / "firmware", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("drive2", std::string("AtomLite"));
  host::Session s(*f, sync, emu::SettingsValues(f->settings_schema()), o);
  std::ifstream in(hdf, std::ios::binary);
  const std::vector<std::uint8_t> card((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  const auto slots = s.core().service<emu::MediaBay>()->slots();
  REQUIRE(slots.size() == 3);
  CHECK(slots[1].id == "hdd");  // in drive 2's place
  s.insert_media(1, card, "demos.hdf");  // (drive 2's slot)
  const auto colours = [&] {
    const auto v = s.core().video();
    std::set<std::uint32_t> c;
    for (int y = 0; y < v.height; ++y) {
      for (int x = 0; x < v.width; ++x) {
        c.insert(v.row(y)[x]);
      }
    }
    return c.size();
  };
  run(s, 900);
  const auto menu = colours();
  CHECK(menu >= 3);  // the menu: blue, orange and white
  CHECK(menu <= 6);
  const auto& def = s.controller();
  auto input = s.make_input();
  for (std::size_t i = 0; i < def.buttons().size(); ++i) {
    if (def.buttons()[i].name == "Key A") {
      input.set_pressed(i, true);
    }
  }
  for (int i = 0; i < 4; ++i) {
    s.run_frame(input);
  }
  run(s, 450);
  CHECK(colours() >= 10);  // Slow Motion's picture
}

// The original Atom: a booted program resets the drive, reads LBA 0 (READ SECTORS) through the latches, &F6 then &F7
// for each word, and checks every byte against the disk (raw sectors, each byte its offset's low byte): the high byte
// (the odd offset) must come first. Green border if all 512 match, red at the first that doesn't.
TEST_CASE("SAM Coupe: the Atom reads a sector, each word's high byte first", "[samcoupe]") {
  std::vector<std::uint8_t> code = {0xF3, 0x3E, 0x10, 0xD3, 0xF5};  // DI : the latch with /RESET low: reset
  const auto reg = [&](std::uint8_t r, std::uint8_t v) {
    // the latch (/RESET high, CS0), then the high byte to &F6 and the low to &F7
    for (const std::uint8_t b : {std::uint8_t{0x3E}, static_cast<std::uint8_t>(0x30 | r), std::uint8_t{0xD3},
                                 std::uint8_t{0xF5}, std::uint8_t{0x3E}, std::uint8_t{0x00}, std::uint8_t{0xD3},
                                 std::uint8_t{0xF6}, std::uint8_t{0x3E}, v, std::uint8_t{0xD3}, std::uint8_t{0xF7}}) {
      code.push_back(b);
    }
  };
  reg(2, 1);     // one sector
  reg(3, 0);     // LBA 0
  reg(4, 0);
  reg(5, 0);
  reg(6, 0xE0);  // LBA, device 0
  reg(7, 0x20);  // READ SECTORS
  for (const std::uint8_t b : std::initializer_list<std::uint8_t>{
           0x3E, 0x30, 0xD3, 0xF5,  // the data register
           0x1E, 0x00,              // LD E,0: the word's low byte's offset
           0x06, 0x00,              // LD B,0: 256 words
           // loop:
           0xDB, 0xF6,              // IN A,(&F6): the high byte
           0x53, 0x14, 0xBA,        // LD D,E : INC D : CP D
           0x20, 0x0F,              // JR NZ,fail
           0xDB, 0xF7,              // IN A,(&F7): the low byte
           0xBB,                    // CP E
           0x20, 0x0A,              // JR NZ,fail
           0x1C, 0x1C,              // INC E : INC E
           0x10, 0xF0,              // DJNZ loop
           0x3E, 0x04, 0xD3, 0xFE,  // green
           0x18, 0xFE,              // JR $
           // fail:
           0x3E, 0x02, 0xD3, 0xFE,  // red
           0x18, 0xFE,              // JR $
       }) {
    code.push_back(b);
  }
  std::vector<std::uint8_t> sbt(0x100, 0);
  REQUIRE(code.size() < 0xF7);
  std::copy(code.begin(), code.end(), sbt.begin());
  const char sig[] = "BOOT";
  std::copy(sig, sig + 4, sbt.begin() + 0xF7);
  std::vector<std::uint8_t> disk(512 * 2048);  // 1 MB of raw sectors
  for (std::size_t i = 0; i < disk.size(); ++i) {
    disk[i] = static_cast<std::uint8_t>(i);
  }
  auto s = boot("Coupe512", {{"drive2", "Atom"}});
  const auto slots = s->core().service<emu::MediaBay>()->slots();
  REQUIRE(slots.size() == 3);
  CHECK(slots[1].id == "hdd");
  s->insert_media(1, disk, "raw.hdf");
  run(*s, 300);
  s->insert_media(0, sbt, "atom.sbt");
  run(*s, 600);
  const auto corner = s->core().video().row(0)[0];
  const int r = (corner >> 16) & 0xFF, g = (corner >> 8) & 0xFF, b = corner & 0xFF;
  INFO("border " << r << "," << g << "," << b);
  CHECK(g > 100);
  CHECK(r < 60);
  CHECK(b < 60);
}

// With the Atom fitted (no disk), a state saved at N/2 and reloaded runs the same.
TEST_CASE("SAM Coupe: determinism with the Atom", "[samcoupe]") {
  const auto* f = cores::find_core("samcoupe");
  REQUIRE(f != nullptr);
  emu::SettingsValues sync(f->sync_schema());
  sync.set("drive2", std::string("Atom"));
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  const auto report = host::verify_determinism(*f, sync, 200, 1, o);
  INFO(report.check << " at frame " << report.frame << ": " << report.detail);
  CHECK(report.passed);
}

// With the Atom Lite fitted (no card, no boot ROM), a state saved at N/2 and reloaded runs the same.
TEST_CASE("SAM Coupe: determinism with the Atom Lite", "[samcoupe]") {
  const auto* f = cores::find_core("samcoupe");
  REQUIRE(f != nullptr);
  emu::SettingsValues sync(f->sync_schema());
  sync.set("drive2", std::string("AtomLite"));
  sync.set("atom_boot_rom", false);
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  const auto report = host::verify_determinism(*f, sync, 200, 1, o);
  INFO(report.check << " at frame " << report.frame << ": " << report.detail);
  CHECK(report.passed);
}

TEST_CASE("SAM Coupe: the Z80's trace, registers, disassembly and hooks", "[samcoupe]") {
  auto s = boot();
  auto* tracer = s->core().service<emu::Tracer>();
  auto* hooks = s->core().service<emu::ExecHooks>();
  auto* debug = s->core().service<emu::Debuggable>();
  auto* dis = s->core().service<emu::Disassembler>();
  REQUIRE(tracer != nullptr);
  REQUIRE(hooks != nullptr);
  REQUIRE(debug != nullptr);
  REQUIRE(dis != nullptr);
  CHECK(dis->cpu_name() == "Z80");
  CHECK(dis->pc_register() == "PC");
  REQUIRE(frames_to_basic(*s, 1500) > 0);  // (SAM BASIC, with its frame interrupt)
  int lines = 0, executed = 0, steps = 0, interrupts = 0, outs = 0;
  std::string first;
  tracer->set_trace_sink([&](const emu::TraceLine& l) {
    if (l.registers.empty()) {
      ++interrupts;
      return;
    }
    if (first.empty()) {
      first = l.disassembly;
    }
    ++lines;
  });
  hooks->set_exec_hook([&](std::uint64_t) { ++executed; });
  CHECK(hooks->set_step_hook([&](const emu::ExecHooks::Step&) { ++steps; }));
  CHECK(hooks->set_port_write_hook([&](std::uint64_t, std::uint8_t) { ++outs; }));
  const auto before = debug->total_cycles();
  run(*s, 3);
  tracer->set_trace_sink({});
  hooks->set_exec_hook({});
  hooks->set_step_hook({});
  hooks->set_port_write_hook({});
  const auto cycles = debug->total_cycles() - before;  // three frames of 119,808 T-states (give or take the last instruction)
  CHECK(cycles + 32 > 3u * 119'808);
  CHECK(cycles < 3u * 119'808 + 32);
  CHECK(lines > 5'000);
  CHECK(executed == lines);
  CHECK(steps == lines);
  CHECK(interrupts >= 3);  // the frame interrupt
  CHECK(!first.empty());
  std::uint64_t pc = 0;
  bool has_pc = false;
  for (const auto& r : debug->registers()) {
    if (r.name == "PC") {
      has_pc = true;
      pc = r.value;
    }
  }
  CHECK(has_pc);
  CHECK(dis->disassemble(pc).length > 0);
  CHECK(debug->set_register("BC", 0x1234));
  bool bc = false;
  for (const auto& r : debug->registers()) {
    bc = bc || (r.name == "BC" && r.value == 0x1234);
  }
  CHECK(bc);
  // the trace changes nothing: a run with it and one without end the same
  auto a = boot();
  auto b = boot();
  a->core().service<emu::Tracer>()->set_trace_sink([](const emu::TraceLine&) {});
  run(*a, 20);
  run(*b, 20);
  CHECK(a->save_state() == b->save_state());
}

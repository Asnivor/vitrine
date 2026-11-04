// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The AY ripper on a program assembled here and run on a 128: an IM 2 handler at &9393 calls a
// "player" at &A000, which counts in &B000 and writes the count to tone A's period, with the
// mixer and volume set. The ripper must find &A000 as the player, take the memory as the tune began,
// and the .ay it makes must reproduce the game's registers frame for frame.

#include "cores/jukebox/ay_file.h"
#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"
#include "jukebox/rip/ay_ripper.h"
#include "jukebox/rip/rip.h"

#include "support/temp_path.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

using namespace vitrine;

namespace {

std::unique_ptr<host::Session> spectrum128() {
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", std::string("ZXSpectrum128"));
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  return std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), o);
}

void poke(emu::MemoryDomain& bus, std::uint16_t at, const std::vector<std::uint8_t>& bytes) {
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    bus.poke(at + i, bytes[i]);
  }
}

} // namespace

TEST_CASE("AY ripper: finds an interrupt-driven player and rips it as an .ay that plays the same", "[jukebox][rip]") {
  auto s = spectrum128();
  const auto idle = s->make_input();
  for (int i = 0; i < 100; ++i) {
    s->run_frame(idle);
  }
  auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
  REQUIRE(bus != nullptr);
  // main: DI; LD A,&91; LD I,A; IM 2; LD SP,&8FF0; EI; loop: JR loop
  poke(*bus, 0x8000, {0xF3, 0x3E, 0x91, 0xED, 0x47, 0xED, 0x5E, 0x31, 0xF0, 0x8F, 0xFB, 0x18, 0xFE});
  for (std::uint16_t a = 0x9100; a <= 0x9200; ++a) {
    bus->poke(a, 0x93);
  }
  // handler: PUSH AF; PUSH BC; PUSH HL; CALL &A000; POP HL; POP BC; POP AF; EI; RETI
  poke(*bus, 0x9393, {0xF5, 0xC5, 0xE5, 0xCD, 0x00, 0xA0, 0xE1, 0xC1, 0xF1, 0xFB, 0xED, 0x4D});
  // player: LD HL,(&B000); INC HL; LD (&B000),HL;
  //         LD BC,&FFFD; LD A,7; OUT (C),A; LD B,&BF; LD A,&3E; OUT (C),A
  //         LD B,&FF; LD A,8; OUT (C),A; LD B,&BF; LD A,15; OUT (C),A
  //         LD B,&FF; XOR A; OUT (C),A; LD B,&BF; OUT (C),L; RET
  poke(*bus, 0xA000, {0x2A, 0x00, 0xB0, 0x23, 0x22, 0x00, 0xB0, 0x01, 0xFD, 0xFF, 0x3E, 0x07, 0xED, 0x79,
                      0x06, 0xBF, 0x3E, 0x3E, 0xED, 0x79, 0x06, 0xFF, 0x3E, 0x08, 0xED, 0x79, 0x06, 0xBF,
                      0x3E, 0x0F, 0xED, 0x79, 0x06, 0xFF, 0xAF, 0xED, 0x79, 0x06, 0xBF, 0xED, 0x69, 0xC9});
  poke(*bus, 0xB000, {0x40, 0x00});

  jukebox::AyRipper ripper(*s);
  ripper.log_frames = 200;
  REQUIRE(s->core().service<emu::Debuggable>()->set_register("PC", 0x8000));
  for (int i = 0; i < 400; ++i) {
    s->run_frame(idle);
    ripper.frame_done();
  }
  REQUIRE(ripper.tunes().size() == 1);
  auto tune = ripper.tunes().front();
  CHECK(tune.play == 0xA000);
  REQUIRE(tune.path.size() == 2);
  CHECK(tune.path[0] == 0x9393);
  CHECK_FALSE(tune.pages_memory);
  CHECK_FALSE(tune.calls_rom);
  CHECK(tune.registers.size() == 200);
  // the memory as the tune began: the count not yet moved on
  CHECK(tune.memory[0xB000 - 0x4000] == 0x40);

  jukebox::verify(tune);
  CHECK(tune.verified);
  CHECK(tune.play == 0xA000);
  CHECK(tune.match == 1.0);

  // and as a file
  const auto bytes = cores::ay::write(jukebox::to_file({tune}, "Test", "Vitrine"));
  REQUIRE(bytes.has_value());
  const auto f = cores::ay::parse(*bytes);
  REQUIRE(f.has_value());
  CHECK(f->songs.front().interrupt == 0xA000);
  CHECK(f->misc == "Test (ripped by Vitrine)");

  // exported for the jukebox: only what can be an .ay, named after the game
  jukebox::RipResult result;
  result.tunes = {tune};
  auto paged = tune;
  paged.pages_memory = true;
  result.tunes.push_back(paged);
  const auto dir = vitrine::test::temp_path("vitrine-ripper-test");
  std::filesystem::remove_all(dir);
  std::string why;
  const auto path = jukebox::export_tunes(result, "Game: Part 1", dir, &why);
  INFO(why);
  REQUIRE(path.has_value());
  CHECK(path->filename() == "Game_ Part 1.ay");
  std::ifstream in(*path, std::ios::binary);
  const std::vector<std::uint8_t> saved((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  const auto g = cores::ay::parse(saved);
  REQUIRE(g.has_value());
  CHECK(g->songs.size() == 1);  // the paging one left out
  in.close();
  std::filesystem::remove_all(dir);

  jukebox::RipResult none;
  CHECK_FALSE(jukebox::export_tunes(none, "Nothing", dir, &why).has_value());
  CHECK(why.find("no music") != std::string::npos);
}

TEST_CASE("AY ripper: the same music found twice is kept once", "[jukebox][rip]") {
  jukebox::RippedTune a;
  for (int f = 0; f < 400; ++f) {
    std::array<std::uint8_t, 14> r{};
    r[0] = static_cast<std::uint8_t>(f * 7);
    r[8] = static_cast<std::uint8_t>(f % 16);
    a.registers.push_back(r);
  }
  a.play = 0xC000;
  // the same tune from another side, taken 10 frames into it
  auto later = a;
  later.registers.erase(later.registers.begin(), later.registers.begin() + 10);
  later.play = 0x8000;
  CHECK(jukebox::same_music(a, later));
  // another tune
  auto other = a;
  other.registers[250][0] ^= 1;
  CHECK_FALSE(jukebox::same_music(a, other));
  // beeper and AY music are never the same
  auto beeper = a;
  beeper.beeper = true;
  CHECK_FALSE(jukebox::same_music(a, beeper));

  std::vector<jukebox::RippedTune> tunes = {a, other, later};
  jukebox::remove_duplicates(tunes);
  CHECK(tunes.size() == 2);
  CHECK(tunes[0].play == 0xC000);
}

// A ripped tune's length (for the player's progress bar and fade): its intro and one time round.
TEST_CASE("Ripper: a tune's length is its intro and one time round its loop", "[jukebox][rip]") {
  std::uint64_t seed = 1;
  const auto noise = [&] {
    seed = seed * 6364136223846793005ull + 1442695040888963407ull;
    return seed >> 11;
  };
  // 300 frames of intro, then a 400-frame loop played three times
  std::vector<std::uint64_t> intro(300), loop(400);
  for (auto& x : intro) x = noise();
  for (auto& x : loop) x = noise();
  std::vector<std::uint64_t> frames = intro;
  for (int i = 0; i < 3; ++i) frames.insert(frames.end(), loop.begin(), loop.end());
  CHECK(jukebox::loop_length(frames) == 700);
  // a tune that ends: 900 frames of music, then silence
  std::vector<std::uint64_t> ends;
  for (int i = 0; i < 900; ++i) ends.push_back(noise());
  ends.insert(ends.end(), 600, 0);
  CHECK(jukebox::loop_length(ends) == 900);
  // no loop yet
  std::vector<std::uint64_t> wandering;
  for (int i = 0; i < 2000; ++i) wandering.push_back(noise());
  CHECK(jukebox::loop_length(wandering) == 0);
}

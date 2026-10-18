// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// VGM logs recorded from a running machine: a SAM Coupé booting a little program that turns the SAA's
// channel 1 on and steps its tone a frame at a time (a 256-frame loop). The whole log, the rip (from
// the first sound, once round the loop, the loop point set), and the jukebox playing the rip.

#include "cores/jukebox/jukebox.h"
#include "cores/jukebox/vgm.h"
#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"
#include "jukebox/rip/rip.h"
#include "jukebox/rip/vgm_recorder.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <vector>

using namespace vitrine;

namespace {

std::unique_ptr<host::Session> sam() {
  const auto* f = cores::find_core("samcoupe");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  return std::make_unique<host::Session>(*f, emu::SettingsValues(f->sync_schema()),
                                         emu::SettingsValues(f->settings_schema()), o);
}

// An SBT boot file: sound on, channel 1 at full level in octave 4 with its tone on, then each frame
// (HALT) the next tone offset.
std::vector<std::uint8_t> stepping_tone() {
  std::vector<std::uint8_t> code = {0xF3};  // DI
  const auto saa = [&](std::uint8_t reg, std::uint8_t value) {
    code.insert(code.end(), {0x01, 0xFF, 0x01, 0x3E, reg, 0xED, 0x79,      // LD BC,&1FF : LD A,reg : OUT (C),A
                             0x01, 0xFF, 0x00, 0x3E, value, 0xED, 0x79});  // LD BC,&FF : LD A,value : OUT (C),A
  };
  saa(0x1C, 0x01);
  saa(0x00, 0xFF);
  saa(0x10, 0x04);
  saa(0x14, 0x01);
  code.insert(code.end(), {0x01, 0xFF, 0x01, 0x3E, 0x08, 0xED, 0x79, 0x01, 0xFF, 0x00});  // select the offset
  code.insert(code.end(), {0x1E, 0x00, 0xFB,                         // LD E,0 : EI
                           0x76, 0x1C, 0x7B, 0xED, 0x79, 0x18, 0xF9});  // HALT : INC E : LD A,E : OUT (C),A : JR
  std::vector<std::uint8_t> sbt(0x100, 0);
  std::copy(code.begin(), code.end(), sbt.begin());
  const char sig[] = "BOOT";
  std::copy(sig, sig + 4, sbt.begin() + 0xF7);
  return sbt;
}

void run(host::Session& s, int frames, jukebox::VgmRecorder* rec = nullptr) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
    if (rec != nullptr) {
      rec->frame_done();
    }
  }
}

} // namespace

TEST_CASE("VGM recorder: a SAM's SAA music, whole and ripped with its loop", "[jukebox][vgm][samcoupe]") {
  auto s = sam();
  run(*s, 300);
  jukebox::VgmRecorder rec(*s);
  s->insert_media(0, stepping_tone(), "tone.sbt");
  run(*s, 1200, &rec);
  REQUIRE(rec.frames() == 1200);

  cores::vgm::Tag tag;
  tag.title = "Stepping Tone";
  tag.system = "SAM Coupé";
  const auto whole = cores::vgm::parse(rec.whole(tag));
  REQUIRE(whole.has_value());
  CHECK(whole->saa_clock == 8'000'000);
  CHECK(whole->ay_clock == 0);
  CHECK(whole->title == "Stepping Tone");
  CHECK(whole->system == "SAM Coupé");
  // 1200 frames of 119,808 T-states at 6 MHz, at 44.1 kHz
  const auto expected = static_cast<std::uint32_t>(1200ull * 119'808 * 44'100 / 6'000'000);
  CHECK(whole->total_samples + 1 >= expected);
  CHECK(whole->total_samples <= expected + 1);
  CHECK(whole->loop_at == 0);

  const auto rip = rec.rip(tag);
  REQUIRE(rip.has_value());
  CHECK(rip->start_frame > 0);  // the boot's silence is cut
  CHECK(rip->looped);
  CHECK(rip->length_frames - rip->loop_frame == 256);
  const auto log = cores::vgm::parse(rip->file);
  REQUIRE(log.has_value());
  CHECK(log->loop_at != 0);
  CHECK(log->loop_samples > 256 * 880);
  CHECK(log->loop_samples < 256 * 884);

  // the jukebox plays it: channel 1 on, at full level
  const auto& jf = cores::jukebox_factory();
  host::Session j(jf, emu::SettingsValues(jf.sync_schema()), emu::SettingsValues(jf.settings_schema()));
  j.insert_media(0, rip->file, "tone.vgm");
  run(j, 20);
  auto* domains = j.core().service<emu::MemoryDomains>();
  CHECK(domains->find("SAA registers")->peek(0x00) == 0xFF);
  CHECK(domains->find("SAA registers")->peek(0x14) == 0x01);
  CHECK(domains->find("SAA registers")->peek(0x1C) == 0x01);
  int peak = 0;
  for (const auto v : j.core().audio().samples) {
    peak = std::max(peak, static_cast<int>(v < 0 ? -v : v));
  }
  CHECK(peak > 500);
}

TEST_CASE("VGM recorder: a BBC Micro's SOUND, its SN76489 writes frame by frame", "[jukebox][vgm][bbcmicro]") {
  const auto rom_dir = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "firmware" / "bbc";
  if (!std::filesystem::exists(rom_dir / "OS12.ROM")) {
    SKIP("The Acorn ROMs are not in tests/data/local/firmware/bbc");
  }
  const auto* f = cores::find_core("bbcmicro");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(rom_dir, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  host::Session s(*f, emu::SettingsValues(f->sync_schema()), emu::SettingsValues(f->settings_schema()), o);
  run(s, 150);  // past the power-on beep, to BASIC
  jukebox::VgmRecorder rec(s);
  // SOUND 1,-15,100,20: a second of a tone at full volume
  const auto press = [&](std::initializer_list<const char*> keys) {
    auto in = s.make_input();
    for (const char* k : keys) {
      in.set_pressed(*s.controller().find_button(k), true);
    }
    for (int i = 0; i < 4; ++i) {
      s.run_frame(in);
      rec.frame_done();
    }
    run(s, 4, &rec);
  };
  for (const char* k : {"Key S", "Key O", "Key U", "Key N", "Key D", "Key 1", "Key Comma"}) {
    press({k});
  }
  press({"Key Minus"});
  for (const char* k : {"Key 1", "Key 5", "Key Comma", "Key 1", "Key 0", "Key 0", "Key Comma", "Key 2", "Key 0", "Key RETURN"}) {
    press({k});
  }
  run(s, 100, &rec);

  const auto rip = rec.rip({});
  REQUIRE(rip.has_value());
  const auto log = cores::vgm::parse(rip->file);
  REQUIRE(log.has_value());
  CHECK(log->sn_clock == 4'000'000);
  CHECK(log->sn_feedback == 0x0003);
  CHECK(log->sn_width == 15);
  CHECK(log->sn_flags == 1);
  CHECK(log->ay_clock == 0);
  // the writes: few (each frame's own, not every earlier frame's again), a channel at full volume
  cores::vgm::Player p(std::make_shared<const cores::vgm::File>(*log));
  std::vector<cores::vgm::Write> w, all;
  for (int i = 0; i < 200 && !p.ended(); ++i) {
    p.next(882, w);
    all.insert(all.end(), w.begin(), w.end());
  }
  CHECK(all.size() < 200);
  CHECK(std::any_of(all.begin(), all.end(), [](const auto& x) { return (x.value & 0x90) == 0x90 && (x.value & 0x0F) == 0; }));
  CHECK(rip->length_frames >= 40);  // the tone's second (its envelope's release after)
}

TEST_CASE("VGM recorder: a machine with no sound chip to log is refused", "[jukebox][vgm]") {
  const auto& f = cores::jukebox_factory();
  host::Session j(f, emu::SettingsValues(f.sync_schema()), emu::SettingsValues(f.settings_schema()));
  CHECK_THROWS(jukebox::VgmRecorder(j));
}

namespace {

// A one-track EDSK whose sectors are numbered from `first_id` (nine of 512 bytes).
std::vector<std::uint8_t> one_track_dsk(std::uint8_t first_id) {
  std::vector<std::uint8_t> d(0x100, 0);
  const char sig[] = "EXTENDED CPC DSK File\r\nDisk-Info\r\n";
  std::copy(sig, sig + 34, d.begin());
  d[0x30] = 1;
  d[0x31] = 1;
  d[0x34] = 0x13;  // 0x1300 bytes: the track header and nine sectors
  std::vector<std::uint8_t> t(0x100, 0);
  const char tsig[] = "Track-Info\r\n";
  std::copy(tsig, tsig + 12, t.begin());
  t[0x14] = 2;
  t[0x15] = 9;
  t[0x16] = 0x4E;
  t[0x17] = 0xE5;
  for (int s = 0; s < 9; ++s) {
    auto* e = t.data() + 0x18 + s * 8;
    e[0] = 0;
    e[1] = 0;
    e[2] = static_cast<std::uint8_t>(first_id + s);
    e[3] = 2;
    e[6] = 0x00;
    e[7] = 0x02;
  }
  d.insert(d.end(), t.begin(), t.end());
  d.resize(d.size() + 9 * 512, 0xE5);
  return d;
}

} // namespace

TEST_CASE("Ripper: a CPC disc, tape, cartridge or snapshot is told from a Spectrum's", "[jukebox][rip]") {
  CHECK(jukebox::is_cpc_medium("game.dsk", one_track_dsk(0xC1)));   // the CPC's data format
  CHECK(jukebox::is_cpc_medium("game.dsk", one_track_dsk(0x41)));   // its system format
  CHECK_FALSE(jukebox::is_cpc_medium("game.dsk", one_track_dsk(1)));  // the +3's
  CHECK(jukebox::is_cpc_medium("game.cdt", std::vector<std::uint8_t>(16, 0)));
  CHECK(jukebox::is_cpc_medium("game.cpr", std::vector<std::uint8_t>(16, 0)));
  std::vector<std::uint8_t> sna(0x100, 0);
  CHECK_FALSE(jukebox::is_cpc_medium("game.sna", sna));  // a Spectrum .sna
  std::copy_n("MV - SNA", 8, sna.begin());
  CHECK(jukebox::is_cpc_medium("game.sna", sna));
  CHECK_FALSE(jukebox::is_cpc_medium("game.tzx", std::vector<std::uint8_t>(16, 0)));
}

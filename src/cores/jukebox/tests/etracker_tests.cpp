// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// E-Tracker modules on one assembled here: what its lines do to the SAA's registers, frame by frame
// (a note and its sample, a rest, the positions' transposition, an envelope, the noise, the loop), the
// jukebox playing it with a state reloaded; and a real module, if there is one locally.

#include "cores/jukebox/etracker.h"
#include "cores/jukebox/jukebox.h"
#include "cores/jukebox/tracker.h"
#include "common/hash.h"
#include "emu/services.h"
#include "host/session.h"
#include "jukebox/player.h"
#include "jukebox/track.h"
#include "cores/jukebox/vgm.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

using namespace vitrine;
namespace ay = vitrine::cores::ay;

namespace {

void put16(std::vector<std::uint8_t>& d, std::size_t at, std::size_t v) {
  d[at] = static_cast<std::uint8_t>(v);
  d[at + 1] = static_cast<std::uint8_t>(v >> 8);
}

// One pattern of five lines: channel 1 plays note 24 (C, octave 2) with a sample (tone on, left 8,
// right 15) on line 0 and rests on line 4; channel 2 sets noise 3 for its half; channel 4 asks for
// envelope 1 (&96). Positions: the pattern, then again a whole tone up.
std::vector<std::uint8_t> module() {
  std::vector<std::uint8_t> d(0x1E, 0);
  std::memcpy(d.data() + 10, "ETracker (C) BY ESI.", 20);
  std::array<std::size_t, 6> channels{};
  const auto emit = [&](std::initializer_list<std::uint8_t> bytes) {
    const auto at = d.size();
    d.insert(d.end(), bytes);
    return at;
  };
  channels[0] = emit({0x52, 0x72 + 24, 0xD2 + 3, 0x50, 0xD2, 0x51});
  channels[1] = emit({0x10, 0xD2 + 7, 0x51});
  channels[2] = emit({0xD2 + 7, 0x51});
  channels[3] = emit({0x22, 0xD2 + 7, 0x51});
  channels[4] = emit({0xD2 + 7, 0x51});
  channels[5] = emit({0xD2 + 7, 0x51});
  const auto sample = emit({0xFE, 0x11, 0x00, 0xF8, 0xFC});
  const auto samples = emit({0, 0});
  put16(d, samples, sample);
  const auto ornaments = emit({0, 0});
  const auto decode = emit({0xFF, 0x00});
  const auto positions = emit({0x00, 0x62, 0x00, 0xFF});
  const auto patterns = d.size();
  d.resize(d.size() + 12);
  for (std::size_t ch = 0; ch < 6; ++ch) {
    put16(d, patterns + ch * 2, channels[ch]);
  }
  put16(d, 0, positions);
  put16(d, 2, patterns);
  put16(d, 4, samples);
  put16(d, 6, ornaments);
  put16(d, 8, decode);
  d.resize(std::max<std::size_t>(d.size(), 96), 0);
  return d;
}

std::filesystem::path local_module() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/samcoupe/etracker/FILE9.etc";
}

} // namespace

TEST_CASE("E-Tracker: a module is known by its signature, and damage is refused", "[jukebox][etracker]") {
  const auto bytes = module();
  CHECK(ay::looks_like_etracker(bytes));
  std::string error;
  const auto m = ay::parse_etracker(bytes, &error);
  INFO(error);
  REQUIRE(m != nullptr);
  CHECK(m->saa);
  CHECK(m->program == "E-Tracker v1.x");
  // by any of its names, through the common entry point
  for (const char* e : {".etc", ".m", ".sng", ".cop"}) {
    CHECK(ay::is_tracker_extension(e));
    CHECK(ay::parse_tracker_module(bytes, e) != nullptr);
  }
  CHECK(ay::parse_tracker_module(bytes, ".pt3") != nullptr);  // the signature wins over the name

  auto damaged = bytes;
  damaged[1] = 0x80;  // an offset's high byte out of range: not the format
  CHECK_FALSE(ay::looks_like_etracker(damaged));
  auto cut = bytes;
  cut[0] = 0xF0;  // the positions past the end
  CHECK(ay::parse_etracker(cut, &error) == nullptr);
  CHECK(error.find("damaged") != std::string::npos);
}

TEST_CASE("E-Tracker: the lines drive the SAA's registers as ZXTune's player does", "[jukebox][etracker]") {
  const auto m = ay::parse_etracker(module());
  REQUIRE(m != nullptr);
  auto p = m->player();
  std::vector<ay::TrackerFrame> frames;
  for (int i = 0; i < 70; ++i) {
    frames.push_back(p->next_frame());
  }
  const auto reg = [&](int frame, int r) { return static_cast<int>(frames[static_cast<std::size_t>(frame)].saa_registers[static_cast<std::size_t>(r)]); };
  const auto written = [&](int frame, int r) { return (frames[static_cast<std::size_t>(frame)].saa_written >> r & 1) != 0; };

  // line 0: channel 1's note, octave 2 and offset &05, at left 8 right 15, tone on
  CHECK(reg(0, 0x00) == 0xF8);
  CHECK(reg(0, 0x08) == 0x05);
  CHECK((reg(0, 0x10) & 0x07) == 2);
  CHECK((reg(0, 0x14) & 1) == 1);
  // the envelope, on line 0 only; the noise clock every frame, channel 2's noise 3 in the low half
  CHECK(written(0, 0x19));
  CHECK(reg(0, 0x19) == 0x96);
  CHECK_FALSE(written(1, 0x19));
  CHECK(written(1, 0x16));
  CHECK((reg(1, 0x16) & 0x07) == 3);
  // the sample loops on its one line: still sounding at line 3 (frame 23)
  CHECK(reg(23, 0x00) == 0xF8);
  // line 4 (frame 24, tempo 6): a rest silences it
  CHECK(reg(24, 0x00) == 0x00);
  CHECK((reg(24, 0x14) & 1) == 0);
  // the second position (frame 30) is two half-tones up: D, offset &3C, once the note plays again
  CHECK(reg(30, 0x08) == 0x3C);
  CHECK(reg(30, 0x00) == 0xF8);
  CHECK(p->loops() >= 1);  // and it came back round
  // the length: two positions of five lines at tempo 6
  const auto length = ay::tracker_length(*m);
  CHECK(length >= 59);
  CHECK(length <= 60);
}

TEST_CASE("E-Tracker: the jukebox plays a module on the SAA, the same after a state reload", "[jukebox][etracker]") {
  const auto tracks = jukebox::tracks_in("tune.etc", module());
  REQUIRE(tracks.has_value());
  CHECK(tracks->front().misc == "E-Tracker v1.x");

  const auto& f = cores::jukebox_factory();
  host::Session s(f, emu::SettingsValues(f.sync_schema()), emu::SettingsValues(f.settings_schema()));
  s.insert_media(0, module(), "tune.etc");
  const auto idle = s.make_input();
  int peak = 0;
  for (int i = 0; i < 10; ++i) {
    s.run_frame(idle);
    for (const auto v : s.core().audio().samples) {
      peak = std::max(peak, std::abs(static_cast<int>(v)));
    }
  }
  CHECK(peak > 500);
  auto* domains = s.core().service<emu::MemoryDomains>();
  CHECK(domains->find("Chips")->peek(0) == 2);
  CHECK(domains->find("SAA registers")->peek(0x1C) == 0x01);  // sound on

  const auto state = s.save_state();
  const auto hash_run = [&] {
    std::uint64_t h = 0;
    for (int i = 0; i < 80; ++i) {
      s.run_frame(idle);
      h = h * 31 + fnv1a64(std::as_bytes(s.core().audio().samples));
    }
    return h;
  };
  const auto first = hash_run();
  s.load_state(state);
  CHECK(hash_run() == first);
}

TEST_CASE("E-Tracker: a module saved as a VGM log plays the same writes", "[jukebox][etracker][vgm]") {
  const auto tracks = jukebox::tracks_in("tune.etc", module());
  REQUIRE(tracks.has_value());
  std::string error;
  const auto log = jukebox::export_vgm(tracks->front(), module(), &error);
  INFO(error);
  REQUIRE(log.has_value());
  const auto parsed = cores::vgm::parse(*log);
  REQUIRE(parsed.has_value());
  CHECK(parsed->saa_clock == 8'000'000);
  CHECK(parsed->ay_clock == 0);
  CHECK(parsed->total_samples > 50 * 882);

  // played back, frame by frame, the SAA's registers are the module's
  const auto& f = cores::jukebox_factory();
  host::Session a(f, emu::SettingsValues(f.sync_schema()), emu::SettingsValues(f.settings_schema()));
  host::Session b(f, emu::SettingsValues(f.sync_schema()), emu::SettingsValues(f.settings_schema()));
  a.insert_media(0, module(), "tune.etc");
  b.insert_media(0, *log, "tune.vgm");
  const auto idle = a.make_input();
  int same = 0;
  for (int i = 0; i < 50; ++i) {
    a.run_frame(idle);
    b.run_frame(idle);
    auto* da = a.core().service<emu::MemoryDomains>()->find("SAA registers");
    auto* db = b.core().service<emu::MemoryDomains>()->find("SAA registers");
    bool equal = true;
    for (int r = 0; r < 0x1A; ++r) {
      equal &= da->peek(static_cast<std::uint64_t>(r)) == db->peek(static_cast<std::uint64_t>(r));
    }
    same += equal;
  }
  CHECK(same >= 48);  // (the log starts at the first sound: a frame's offset at most)
}

// A real module, from the SAM disk of Poker 18 (TOSEC; kept local, tests/data/local/samcoupe/etracker).
TEST_CASE("E-Tracker: a real module parses, has a length and sounds", "[jukebox][etracker][local]") {
  if (!std::filesystem::exists(local_module())) {
    SKIP("no local E-Tracker module");
  }
  std::ifstream in(local_module(), std::ios::binary);
  const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  const auto m = ay::parse_etracker(bytes);
  REQUIRE(m != nullptr);
  CHECK(ay::tracker_length(*m) > 50 * 10);
  auto p = m->player();
  int sounding = 0;
  for (int i = 0; i < 500; ++i) {
    const auto f = p->next_frame();
    for (int ch = 0; ch < 6; ++ch) {
      sounding += f.saa_registers[static_cast<std::size_t>(ch)] != 0 && (f.saa_registers[0x14] >> ch & 1) != 0;
    }
  }
  CHECK(sounding > 500);
}

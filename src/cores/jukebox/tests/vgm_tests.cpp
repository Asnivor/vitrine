// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// VGM logs in the jukebox, on small logs assembled here: the header and GD3 tag, gzipped logs, the AY and
// the SAA 1099 played from their writes, a loop, a state reloaded; the reverb; and the old core id.

#include "cores/jukebox/jukebox.h"
#include "cores/jukebox/vgm.h"
#include "cores/registry.h"
#include "common/compress.h"
#include "common/hash.h"
#include "devices/sound/reverb/freeverb.h"
#include "emu/services.h"
#include "host/session.h"
#include "jukebox/track.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

using namespace vitrine;
namespace vgm = vitrine::cores::vgm;

namespace {

void put32(std::vector<std::uint8_t>& d, std::size_t at, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) {
    d[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(v >> (8 * i));
  }
}

struct Log {
  std::uint32_t ay_clock = 0, saa_clock = 0, sn_clock = 0;
  std::uint16_t sn_feedback = 0;
  std::uint8_t sn_width = 0, sn_flags = 0;
  std::vector<std::uint8_t> commands;  // the data, ending &66 added
  std::size_t loop_command = 0;        // where in `commands` the loop starts; 0 with no loop
  bool loop = false;
  std::string title;
};

// A VGM 1.71 log: a &100-byte header, the commands, then a GD3 tag if there is a title.
std::vector<std::uint8_t> make_vgm(const Log& log) {
  std::vector<std::uint8_t> d(0x100, 0);
  std::copy_n("Vgm ", 4, d.begin());
  put32(d, 0x08, 0x171);
  put32(d, 0x34, 0x100 - 0x34);
  put32(d, 0x0C, log.sn_clock);
  d[0x28] = static_cast<std::uint8_t>(log.sn_feedback);
  d[0x29] = static_cast<std::uint8_t>(log.sn_feedback >> 8);
  d[0x2A] = log.sn_width;
  d[0x2B] = log.sn_flags;
  put32(d, 0x74, log.ay_clock);
  put32(d, 0xC8, log.saa_clock);
  d.insert(d.end(), log.commands.begin(), log.commands.end());
  d.push_back(0x66);
  // the samples: every wait
  std::uint32_t samples = 0;
  for (std::size_t i = 0; i < log.commands.size();) {
    const auto op = log.commands[i];
    if (op == 0x63) {
      samples += 882;
      i += 1;
    } else if (op == 0x61) {
      samples += log.commands[i + 1] | (log.commands[i + 2] << 8);
      i += 3;
    } else if (op == 0x50) {
      i += 2;  // the SN76489's byte
    } else {
      i += 3;  // &A0 and &BD: two operands
    }
  }
  put32(d, 0x18, samples);
  if (log.loop) {
    put32(d, 0x1C, static_cast<std::uint32_t>(0x100 + log.loop_command - 0x1C));
    put32(d, 0x20, samples);
  }
  if (!log.title.empty()) {
    put32(d, 0x14, static_cast<std::uint32_t>(d.size() - 0x14));
    std::vector<std::uint8_t> strings;
    for (int s = 0; s < 11; ++s) {
      const std::string text = s == 0 ? log.title : s == 2 ? "A Game" : s == 6 ? "Someone" : "";
      for (const char c : text) {
        strings.push_back(static_cast<std::uint8_t>(c));
        strings.push_back(0);
      }
      strings.push_back(0);
      strings.push_back(0);
    }
    const std::size_t at = d.size();
    d.resize(at + 12);
    std::copy_n("Gd3 ", 4, d.begin() + static_cast<std::ptrdiff_t>(at));
    put32(d, at + 4, 0x100);
    put32(d, at + 8, static_cast<std::uint32_t>(strings.size()));
    d.insert(d.end(), strings.begin(), strings.end());
  }
  put32(d, 0x04, static_cast<std::uint32_t>(d.size() - 4));
  return d;
}

// The same log gzipped, as a .vgz: miniz's zlib stream rewrapped (gunzip doesn't check the trailer).
std::vector<std::uint8_t> gzip(const std::vector<std::uint8_t>& d) {
  const auto z = zlib_deflate(d);
  REQUIRE(z.has_value());
  std::vector<std::uint8_t> g = {0x1F, 0x8B, 8, 0, 0, 0, 0, 0, 0, 0xFF};
  g.insert(g.end(), z->begin() + 2, z->end() - 4);
  for (int i = 0; i < 4; ++i) {
    g.push_back(0);
  }
  const auto n = static_cast<std::uint32_t>(d.size());
  for (int i = 0; i < 4; ++i) {
    g.push_back(static_cast<std::uint8_t>(n >> (8 * i)));
  }
  return g;
}

void ay(Log& l, int reg, int value) { l.commands.insert(l.commands.end(), {0xA0, std::uint8_t(reg), std::uint8_t(value)}); }
void saa(Log& l, int reg, int value) { l.commands.insert(l.commands.end(), {0xBD, std::uint8_t(reg), std::uint8_t(value)}); }
void sn(Log& l, int value) { l.commands.insert(l.commands.end(), {0x50, std::uint8_t(value)}); }
void frames(Log& l, int n) { l.commands.insert(l.commands.end(), static_cast<std::size_t>(n), std::uint8_t{0x63}); }

// A second of a tone on the AY's channel A.
Log ay_tone() {
  Log l;
  l.ay_clock = 1'773'400;
  ay(l, 0, 0x80);
  ay(l, 7, 0x3E);
  ay(l, 8, 15);
  frames(l, 50);
  l.title = "AY Tone";
  return l;
}

// A second of a tone on the SAA's channel 3, louder on the right.
Log saa_tone() {
  Log l;
  l.saa_clock = 8'000'000;
  saa(l, 0x1C, 0x02);  // reset the generators
  saa(l, 0x1C, 0x01);  // sound on
  saa(l, 0x02, 0xF8);  // channel 3: left 8, right 15
  saa(l, 0x0A, 0x80);  // its offset
  saa(l, 0x11, 0x04);  // channel 3's octave: &11's low nibble (channels 1 and 2 share &10)
  saa(l, 0x14, 0x04);  // tone on for channel 3
  frames(l, 50);
  return l;
}

// A second of a tone on the SN76489's tone 1, the BBC's chip.
Log sn_tone() {
  Log l;
  l.sn_clock = 4'000'000;
  l.sn_feedback = 0x0003;
  l.sn_width = 15;
  l.sn_flags = 1;
  sn(l, 0x8E);  // tone 1: period &0E | &08 << 4 = 142 (880 Hz at 4 MHz)
  sn(l, 0x08);
  sn(l, 0x90);  // loudest
  frames(l, 50);
  return l;
}

std::unique_ptr<host::Session> player(const emu::SettingsValues* settings = nullptr) {
  const auto& f = cores::jukebox_factory();
  return std::make_unique<host::Session>(f, emu::SettingsValues(f.sync_schema()),
                                         settings != nullptr ? *settings : emu::SettingsValues(f.settings_schema()));
}

// The peak level of each side over `n` frames.
std::pair<int, int> peaks(host::Session& s, int n) {
  int left = 0, right = 0;
  const auto idle = s.make_input();
  for (int i = 0; i < n; ++i) {
    s.run_frame(idle);
    const auto a = s.core().audio().samples;
    for (std::size_t k = 0; k + 1 < a.size(); k += 2) {
      left = std::max(left, std::abs(static_cast<int>(a[k])));
      right = std::max(right, std::abs(static_cast<int>(a[k + 1])));
    }
  }
  return {left, right};
}

int domain(host::Session& s, const char* name, std::uint64_t at) {
  return s.core().service<emu::MemoryDomains>()->find(name)->peek(at);
}

} // namespace

TEST_CASE("VGM: the header, the clocks, the loop and the GD3 tag", "[jukebox][vgm]") {
  auto l = ay_tone();
  l.saa_clock = 8'000'000;
  l.loop = true;
  l.loop_command = 3;
  const auto bytes = make_vgm(l);
  std::string error;
  const auto f = vgm::parse(bytes, &error);
  INFO(error);
  REQUIRE(f.has_value());
  CHECK(f->version == 0x171);
  CHECK(f->ay_clock == 1'773'400);
  CHECK(f->saa_clock == 8'000'000);
  CHECK(f->total_samples == 50 * 882);
  CHECK(f->loop_at == 0x103);
  CHECK(f->title == "AY Tone");
  CHECK(f->game == "A Game");
  CHECK(f->author == "Someone");

  // gzipped, the same
  const auto z = vgm::parse(gzip(bytes));
  REQUIRE(z.has_value());
  CHECK(z->bytes == f->bytes);

  // a log of chips we don't have, and junk, are refused
  Log none;
  frames(none, 2);
  CHECK_FALSE(vgm::parse(make_vgm(none), &error).has_value());
  CHECK(error.find("doesn't have") != std::string::npos);
  CHECK_FALSE(vgm::parse(std::vector<std::uint8_t>(64, 0x20)).has_value());
}

TEST_CASE("VGM: the player hands out each frame's writes at their times, and loops", "[jukebox][vgm]") {
  Log l;
  l.ay_clock = 1'773'400;
  ay(l, 8, 1);
  l.commands.insert(l.commands.end(), {0x61, 100, 0});  // 100 samples
  ay(l, 8, 2);
  frames(l, 1);
  l.loop = true;
  l.loop_command = 0;
  const auto f = std::make_shared<const vgm::File>(*vgm::parse(make_vgm(l)));
  vgm::Player p(f);
  std::vector<vgm::Write> w;
  p.next(882, w);
  REQUIRE(w.size() == 2);
  CHECK((w[0].at == 0 && w[0].value == 1));
  CHECK((w[1].at == 100 && w[1].value == 2));
  p.next(882, w);  // the frame's wait runs 100 samples into this span, then the log loops
  REQUIRE(w.size() == 2);
  CHECK((w[0].at == 100 && w[0].value == 1));
  CHECK((w[1].at == 200 && w[1].value == 2));
  CHECK(p.loops() == 1);
  for (int i = 0; i < 10; ++i) {
    p.next(882, w);
  }
  CHECK(p.loops() >= 9);
  CHECK_FALSE(p.ended());

  // a loop of writes alone, with no time passing, ends rather than spinning
  Log spin;
  spin.ay_clock = 1'773'400;
  ay(spin, 8, 3);
  spin.loop = true;
  vgm::Player q(std::make_shared<const vgm::File>(*vgm::parse(make_vgm(spin))));
  q.next(882, w);
  CHECK(q.ended());
}

TEST_CASE("VGM: an AY log plays its tone, as one track", "[jukebox][vgm]") {
  const auto bytes = make_vgm(ay_tone());
  const auto tracks = jukebox::tracks_in("tone.vgm", bytes);
  REQUIRE(tracks.has_value());
  REQUIRE(tracks->size() == 1);
  CHECK(tracks->front().title == "AY Tone");
  CHECK(tracks->front().length_frames == 50);
  CHECK(tracks->front().fade_frames == 0);  // no loop: it ends

  auto s = player();
  s->insert_media(0, bytes, "tone.vgm");
  const auto [l, r] = peaks(*s, 10);
  CHECK(l > 1000);
  CHECK(r > 300);  // ABC stereo: A is mostly on the left
  CHECK(domain(*s, "AY registers", 8) == 15);
  CHECK(domain(*s, "Chips", 0) == 1);
  CHECK(s->run_frame(s->make_input()).cycles == 88'200);

  // and gzipped, as a .vgz
  auto z = player();
  z->insert_media(0, gzip(bytes), "tone.vgz");
  CHECK(peaks(*z, 10).first == l);
}

TEST_CASE("VGM: an SAA 1099 log plays its tone, in stereo, through its registers", "[jukebox][vgm][saa1099]") {
  auto s = player();
  s->insert_media(0, make_vgm(saa_tone()), "saa.vgm");
  const auto [l, r] = peaks(*s, 10);
  CHECK(domain(*s, "Chips", 0) == 2);
  CHECK(domain(*s, "SAA registers", 0x02) == 0xF8);
  CHECK(domain(*s, "SAA registers", 0x14) == 0x04);
  CHECK(r > 500);
  CHECK(l > 100);
  CHECK(r > l);  // 15 on the right against 8 on the left

  // its channel muted: silence
  const auto& f = cores::jukebox_factory();
  emu::SettingsValues muted(f.settings_schema());
  muted.set("saa_mute_3", true);
  auto m = player(&muted);
  m->insert_media(0, make_vgm(saa_tone()), "saa.vgm");
  const auto [ml, mr] = peaks(*m, 10);
  CHECK(std::max(ml, mr) < 50);
  CHECK(domain(*m, "SAA registers", 0x02) == 0xF8);  // the chip still had it
}

TEST_CASE("VGM: an SN76489 log plays its tone; its header gives the noise variant", "[jukebox][vgm][sn76489]") {
  const auto f = vgm::parse(make_vgm(sn_tone()));
  REQUIRE(f.has_value());
  CHECK(f->sn_clock == 4'000'000);
  CHECK(f->sn_feedback == 0x0003);
  CHECK(f->sn_width == 15);
  CHECK(f->sn_flags == 1);
  vgm::Player p(std::make_shared<const vgm::File>(*f));
  std::vector<vgm::Write> w;
  p.next(882, w);
  REQUIRE(w.size() == 3);
  CHECK((w[0].chip == vgm::Chip::Sn && w[0].value == 0x8E));

  auto s = player();
  s->insert_media(0, make_vgm(sn_tone()), "sn.vgm");
  const auto [l, r] = peaks(*s, 10);
  CHECK(l > 1000);
  CHECK(l == r);  // the SN76489 is mono
  CHECK(domain(*s, "Chips", 0) == 4);

  // muted: silence
  const auto& jf = cores::jukebox_factory();
  emu::SettingsValues muted(jf.settings_schema());
  muted.set("sn_mute_1", true);
  auto m = player(&muted);
  m->insert_media(0, make_vgm(sn_tone()), "sn.vgm");
  CHECK(peaks(*m, 10).first < 50);

  // written back out: the same chip, the same variant
  vgm::Build b;
  b.sn_clock = 3'579'545;
  b.sn_feedback = 0x0009;
  b.sn_width = 16;
  b.sn_flags = 0;
  vgm::put_write(b.commands, vgm::Chip::Sn, 0, 0x9F);
  vgm::put_wait(b.commands, 882);
  b.total_samples = 882;
  const auto back = vgm::parse(vgm::build(b));
  REQUIRE(back.has_value());
  CHECK(back->sn_clock == 3'579'545);
  CHECK(back->sn_feedback == 0x0009);
  CHECK(back->sn_width == 16);
  CHECK(back->sn_flags == 0);
  vgm::Player q(std::make_shared<const vgm::File>(*back));
  q.next(882, w);
  REQUIRE(w.size() == 1);
  CHECK(w[0].value == 0x9F);
}

TEST_CASE("VGM: a log is the same after a state is reloaded", "[jukebox][vgm][determinism]") {
  auto l = saa_tone();
  ay(l, 0, 0x40);
  ay(l, 7, 0x3E);
  ay(l, 8, 12);
  l.ay_clock = 1'773'400;
  frames(l, 50);
  l.loop = true;
  l.sn_clock = 4'000'000;
  sn(l, 0x85);
  sn(l, 0x10);
  sn(l, 0x94);
  sn(l, 0xE4);  // white noise
  sn(l, 0xF6);
  frames(l, 50);
  auto s = player();
  s->insert_media(0, make_vgm(l), "both.vgm");
  peaks(*s, 20);
  CHECK(domain(*s, "Chips", 0) == 7);
  const auto state = s->save_state();
  const auto hash_run = [&] {
    std::uint64_t h = 0;
    const auto idle = s->make_input();
    for (int i = 0; i < 60; ++i) {
      s->run_frame(idle);
      h = h * 31 + fnv1a64(std::as_bytes(s->core().audio().samples));
    }
    return h;
  };
  const auto first = hash_run();
  s->load_state(state);
  CHECK(hash_run() == first);
}

TEST_CASE("Jukebox reverb: off changes nothing; on, a tail rings on after the music stops", "[jukebox][reverb]") {
  // a tenth of a second of tone, then silence
  Log l;
  l.ay_clock = 1'773'400;
  ay(l, 0, 0x80);
  ay(l, 7, 0x3E);
  ay(l, 8, 15);
  frames(l, 5);
  ay(l, 8, 0);
  frames(l, 50);
  const auto bytes = make_vgm(l);
  const auto& f = cores::jukebox_factory();
  const auto tail = [&](bool reverb, int wet) {
    emu::SettingsValues settings(f.settings_schema());
    settings.set("reverb", reverb);
    settings.set("reverb_wet", static_cast<std::int64_t>(wet));
    auto s = player(&settings);
    s->insert_media(0, bytes, "r.vgm");
    peaks(*s, 15);
    return peaks(*s, 3).first;  // a fifth of a second after the tone stops
  };
  CHECK(tail(false, 30) < 50);
  CHECK(tail(false, 100) == tail(false, 30));  // its settings do nothing while it is off
  const auto soft = tail(true, 20), loud = tail(true, 100);
  CHECK(soft > 50);
  CHECK(loud > soft);

  // the reverb alone: silence in, silence out; the same input, the same output
  devices::Freeverb a(48'000), b(48'000);
  std::vector<std::int16_t> quiet(2000, 0);
  a.process(quiet);
  CHECK(std::all_of(quiet.begin(), quiet.end(), [](std::int16_t v) { return v == 0; }));
  std::vector<std::int16_t> x(4000), y;
  for (std::size_t i = 0; i < x.size(); ++i) {
    x[i] = static_cast<std::int16_t>((i / 50) % 2 != 0 ? 8000 : -8000);
  }
  y = x;
  a.process(x);
  b.process(y);
  CHECK(x == y);
}

TEST_CASE("Jukebox: the old id, aymusic, finds it", "[jukebox]") {
  const auto* f = cores::find_core("aymusic");
  REQUIRE(f != nullptr);
  CHECK(f->info().id == "jukebox");
}

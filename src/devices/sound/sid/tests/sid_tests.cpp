// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The SID through Vitrine's wrapper: a gated voice sounds and an idle chip is near silent; OSC3 and ENV3 read
// voice 3 as it runs; the 6581's filter and the 8580's differ; and a savestate taken mid-note carries on
// exactly as the original run did.

#include "devices/sound/sid/sid.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdlib>
#include <vector>

using namespace vitrine;
using namespace vitrine::devices;

namespace {

constexpr unsigned kPalHz = 985'248;

Sid::Config config(Sid::Chip chip) {
  Sid::Config c;
  c.chip = chip;
  c.clock_hz = kPalHz;
  c.sample_rate = 48'000;
  return c;
}

// Runs `cycles`, returning the samples made.
std::vector<std::int16_t> run(Sid& sid, unsigned cycles) {
  const auto room = static_cast<std::size_t>(sid.max_samples(cycles));
  std::vector<std::int16_t> out(room + 64);  // (room past max_samples, to catch it being exceeded)
  const auto made = static_cast<std::size_t>(sid.clock(cycles, out.data()));
  REQUIRE(made <= room);
  out.resize(made);
  return out;
}

// the level about the mean (the output's DC aside)
double rms(const std::vector<std::int16_t>& v) {
  if (v.empty()) {
    return 0.0;
  }
  double mean = 0;
  for (const auto s : v) {
    mean += s;
  }
  mean /= static_cast<double>(v.size());
  double sum = 0;
  for (const auto s : v) {
    sum += (s - mean) * (s - mean);
  }
  return std::sqrt(sum / static_cast<double>(v.size()));
}

// Voice 1: a 440 Hz-ish note, the waveform given, attack 0 and sustain full, gated on; volume full.
void play(Sid& sid, std::uint8_t waveform) {
  sid.write(0x00, 0x00);
  sid.write(0x01, 0x1D);  // about 440 Hz on a PAL clock
  sid.write(0x02, 0x00);
  sid.write(0x03, 0x08);  // a square pulse
  sid.write(0x05, 0x00);  // attack 2 ms, decay 6 ms
  sid.write(0x06, 0xF0);  // sustain full, release 6 ms
  sid.write(0x18, 0x0F);  // volume full, no filter
  sid.write(0x04, static_cast<std::uint8_t>(waveform | 1));
}

} // namespace

TEST_CASE("SID: a gated voice sounds; an idle chip is all but silent", "[sid]") {
  for (const auto chip : {Sid::Chip::Mos6581, Sid::Chip::Csg8580}) {
    Sid sid(config(chip));
    run(sid, kPalHz);  // switched on, the output's DC settles through the external filter (the power-on thump)
    const auto idle = run(sid, kPalHz / 10);
    play(sid, 0x20);  // sawtooth
    const auto note = run(sid, kPalHz / 10);
    INFO((chip == Sid::Chip::Mos6581 ? "6581" : "8580") << ": idle " << rms(idle) << ", note " << rms(note));
    CHECK(note.size() > 4700);  // 48 kHz for a tenth of a second
    CHECK(note.size() < 4900);
    CHECK(rms(note) > 20 * rms(idle) + 500);
  }
}

TEST_CASE("SID: OSC3 and ENV3 read voice 3 as it runs", "[sid]") {
  Sid sid(config(Sid::Chip::Mos6581));
  sid.write(0x0E, 0x00);
  sid.write(0x0F, 0x40);  // a fast sawtooth on voice 3
  sid.write(0x13, 0x80);  // attack slow enough to watch, decay 0
  sid.write(0x14, 0xF0);
  sid.write(0x12, 0x21);  // sawtooth, gated
  std::vector<int> osc, env;
  for (int i = 0; i < 20; ++i) {
    run(sid, 997);
    osc.push_back(sid.read(0x1B));
    env.push_back(sid.read(0x1C));
  }
  // the sawtooth's top bits move; the envelope climbs
  int changes = 0;
  for (std::size_t i = 1; i < osc.size(); ++i) {
    changes += osc[i] != osc[i - 1] ? 1 : 0;
  }
  CHECK(changes > 10);
  CHECK(env.back() > env.front());
}

TEST_CASE("SID: the 6581's filter and the 8580's differ", "[sid]") {
  // At the cutoff register's bottom the 8580's low pass is down to tens of hertz, the 6581's still a couple
  // of hundred: the note through each, against the note unfiltered
  std::vector<double> ratio;
  for (const auto chip : {Sid::Chip::Mos6581, Sid::Chip::Csg8580}) {
    Sid sid(config(chip));
    run(sid, kPalHz);
    play(sid, 0x20);
    const double open = rms(run(sid, kPalHz / 10));
    sid.write(0x15, 0x00);
    sid.write(0x16, 0x00);  // the lowest cutoff
    sid.write(0x17, 0x01);  // no resonance, voice 1 through the filter
    sid.write(0x18, 0x1F);  // low pass, volume full
    run(sid, kPalHz / 10);
    ratio.push_back(rms(run(sid, kPalHz / 10)) / open);
  }
  INFO("through the low pass: 6581 " << ratio[0] << ", 8580 " << ratio[1]);
  CHECK(ratio[0] > 2.0 * ratio[1]);
}

TEST_CASE("SID: twenty seconds of cycles make twenty seconds of sound", "[sid]") {
  for (const double clock : {985'248.0, 1'022'727.0, 1'013'399.0}) {
    Sid::Config settings = config(Sid::Chip::Mos6581);
    settings.clock_hz = clock;
    Sid sid(settings);
    std::size_t samples = 0;
    for (int part = 0; part < 200; ++part) {
      samples += run(sid, static_cast<unsigned>(clock) / 10).size();
    }
    constexpr std::size_t kExpected = 20 * 48'000;
    CHECK(samples >= kExpected - 10);
    CHECK(samples <= kExpected + 10);
  }
}

TEST_CASE("SID: a state taken mid-note carries on exactly", "[sid]") {
  for (const auto chip : {Sid::Chip::Mos6581, Sid::Chip::Csg8580}) {
    Sid a(config(chip));
    play(a, 0x40 | 0x10);  // pulse and triangle
    a.write(0x17, 0x71);
    a.write(0x18, 0x5F);  // band pass
    run(a, 12'345);
    std::vector<std::byte> state;
    {
      auto w = emu::StateArchive::writer(state);
      a.sync_state(w);
    }
    const auto expected = run(a, 50'000);
    const int osc = a.read(0x1B), env = a.read(0x1C);

    Sid b(config(chip));
    auto r = emu::StateArchive::reader(state);
    b.sync_state(r);
    r.finish();
    CHECK(run(b, 50'000) == expected);
    CHECK(b.read(0x1B) == osc);
    CHECK(b.read(0x1C) == env);
  }
}

// The samples' digest for a fixed script on each chip, printed: run on MSVC, GCC and Clang to check the SID's
// floating-point table building and mixing come out the same (docs/c64.md §9a).
TEST_CASE("SID: the samples' digest, for comparing compilers", "[.sid-digest]") {
  for (const auto chip : {Sid::Chip::Mos6581, Sid::Chip::Csg8580}) {
    Sid sid(config(chip));
    play(sid, 0x40 | 0x20);  // pulse and sawtooth combined
    sid.write(0x15, 0x05);
    sid.write(0x16, 0x40);
    sid.write(0x17, 0xA1);
    sid.write(0x18, 0x3F);  // low and band pass
    std::uint64_t h = 1469598103934665603ULL;
    for (int i = 0; i < 20; ++i) {
      for (const auto s : run(sid, kPalHz / 10)) {
        h = (h ^ static_cast<std::uint16_t>(s)) * 1099511628211ULL;
      }
      sid.write(0x16, static_cast<std::uint8_t>(0x10 + i * 8));
    }
    WARN((chip == Sid::Chip::Mos6581 ? "6581" : "8580") << " digest " << std::hex << h);
  }
}

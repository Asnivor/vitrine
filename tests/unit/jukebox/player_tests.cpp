// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/jukebox/ay_file.h"
#include "jukebox/player.h"
#include "jukebox/playlist.h"
#include "jukebox/track.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdlib>

using namespace vitrine;
namespace ay = vitrine::cores::ay;

namespace {

// Song 1 plays a steady tone on channel A (INIT sets the mixer and volume; INTERRUPT is a RET).
// Song 2 makes no sound at all.
std::vector<std::uint8_t> file(std::uint16_t length = 100, std::uint16_t fade = 50) {
  std::vector<std::uint8_t> code(0x200, 0);
  const std::vector<std::uint8_t> init = {0x01, 0xFD, 0xFF, 0x3E, 0x07, 0xED, 0x79, 0x06, 0xBF, 0x3E, 0x3E, 0xED, 0x79,
                                          0x06, 0xFF, 0x3E, 0x08, 0xED, 0x79, 0x06, 0xBF, 0x3E, 0x0F, 0xED, 0x79, 0x06,
                                          0xFF, 0xAF, 0xED, 0x79, 0x06, 0xBF, 0x3E, 0x80, 0xED, 0x79, 0xC9};
  std::copy(init.begin(), init.end(), code.begin());
  code[0x100] = 0xC9;  // INTERRUPT: RET (and song 2's INIT)
  ay::File f;
  f.author = "Vitrine";
  f.misc = "Jukebox test";
  ay::Song tone;
  tone.name = "Tone";
  tone.length_frames = length;
  tone.fade_frames = fade;
  tone.stack = 0xF000;
  tone.init = 0x8000;
  tone.interrupt = 0x8100;
  tone.blocks = {{0x8000, code}};
  ay::Song quiet = tone;
  quiet.name = "";
  quiet.init = 0x8100;
  quiet.length_frames = 0;
  f.songs = {tone, quiet};
  return *ay::write(f);
}

int peak(std::span<const std::int16_t> a) {
  int p = 0;
  for (const auto v : a) {
    p = std::max(p, std::abs(static_cast<int>(v)));
  }
  return p;
}

} // namespace

TEST_CASE("Jukebox: a music file's tracks", "[jukebox]") {
  const auto tracks = jukebox::tracks_in("test.ay", file());
  REQUIRE(tracks.has_value());
  REQUIRE(tracks->size() == 2);
  CHECK((*tracks)[0].title == "Tone");
  CHECK((*tracks)[1].title == "test 2");  // unnamed: the file's name and number
  CHECK((*tracks)[0].author == "Vitrine");
  CHECK((*tracks)[0].core == "jukebox");
  CHECK((*tracks)[0].length_frames == 100);
  CHECK(jukebox::is_music_file("x/Y.AY"));
  CHECK_FALSE(jukebox::is_music_file("x/y.tap"));
  std::string error;
  CHECK_FALSE(jukebox::tracks_in("game.tap", file(), &error).has_value());
}

TEST_CASE("Jukebox: a track plays to its length, then fades out", "[jukebox]") {
  const auto tracks = jukebox::tracks_in("test.ay", file(100, 50));
  jukebox::Player p((*tracks)[0], file(100, 50));
  int loud = 0, at_end = 0;
  while (p.step()) {
    if (p.frame() == 90) {
      loud = peak(p.audio());
    }
    if (p.frame() == 145) {
      at_end = peak(p.audio());
    }
  }
  CHECK(p.frame() == 150);
  CHECK_FALSE(p.ended_on_silence());
  CHECK(loud > 1000);
  CHECK(at_end < loud / 4);
}

TEST_CASE("Jukebox: a silent track ends on silence", "[jukebox]") {
  const auto tracks = jukebox::tracks_in("test.ay", file());
  jukebox::PlayerOptions o;
  o.silence_frames = 25;
  jukebox::Player p((*tracks)[1], file(), o);
  while (p.step()) {
  }
  CHECK(p.ended_on_silence());
  CHECK(p.frame() == 50);  // never sounded: twice the silence allowance
  CHECK(p.length_frames() == o.default_length_frames);
}

TEST_CASE("Jukebox: a playlist of songs from several files is one .ay", "[jukebox]") {
  const auto a = file(100, 50);
  auto other = cores::ay::parse(file());
  REQUIRE(other.has_value());
  other->author = "Someone else";
  other->songs[0].name = "Other tone";
  const auto b = *cores::ay::write(*other);

  std::string why;
  const auto list = jukebox::build_playlist({{"a.ay", a, 0, "First"}, {"b.ay", b, 0, ""}, {"a.ay", a, 1, "Quiet"}},
                                            "My list", &why);
  INFO(why);
  REQUIRE(list.has_value());
  const auto f = cores::ay::parse(*list);
  REQUIRE(f.has_value());
  REQUIRE(f->songs.size() == 3);
  CHECK(f->songs[0].name == "First");
  CHECK(f->songs[1].name == "Other tone");  // its own name when none is given
  CHECK(f->songs[2].name == "Quiet");
  CHECK(f->author == "Various");
  CHECK(f->misc == "My list");
  CHECK(f->songs[0].length_frames == 100);
  // the songs play as before: the first sounds
  const auto tracks = jukebox::tracks_in("list.ay", *list);
  REQUIRE(tracks.has_value());
  jukebox::Player p((*tracks)[0], *list);
  int loudest = 0;
  for (int i = 0; i < 60 && p.step(); ++i) {
    loudest = std::max(loudest, peak(p.audio()));
  }
  CHECK(loudest > 1000);

  CHECK_FALSE(jukebox::build_playlist({}, "Empty", &why).has_value());
  CHECK_FALSE(jukebox::build_playlist({{"a.ay", a, 7, ""}}, "Bad", &why).has_value());
  CHECK(why.find("no song 8") != std::string::npos);
}

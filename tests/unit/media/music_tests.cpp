// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/music/ay/ay_file.h"
#include "devices/sound/music/sid/sid_file.h"
#include "devices/sound/music/vgm/vgm.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine {
namespace {

using Bytes = std::vector<std::uint8_t>;

std::string fact(const media::Medium& m, std::string_view name) {
  const auto it = std::ranges::find(m.facts, name, &media::Fact::name);
  return it != m.facts.end() ? it->value : "";
}

media::Medium open(const Bytes& image, const std::string& name, std::string_view format) {
  auto m = media::open_medium(image, name);
  REQUIRE(m.format() != nullptr);
  CHECK(m.format()->id == format);
  CHECK(m.format()->kind == media::Kind::Music);
  return m;
}

} // namespace

TEST_CASE("Media: an .ay shows its tunes and their memory", "[media][music]") {
  devices::ay::File file;
  file.author = "Someone";
  devices::ay::Song song;
  song.name = "First";
  song.length_frames = 50 * 65;
  song.stack = 0xBFFF;
  song.init = 0xC000;
  song.blocks.push_back({0xC000, Bytes(32, 0xC9)});
  file.songs = {song};
  const auto image = devices::ay::write(file);
  REQUIRE(image);
  const auto m = open(*image, "tune.ay", "ay");
  CHECK(m.problem.empty());
  CHECK(fact(m, "author") == "Someone");
  CHECK(fact(m, "tune 1") == "First (1:05)");
  REQUIRE(m.volumes.size() == 1);
  const auto files = m.volumes[0].files->list();
  REQUIRE(files.size() == 1);
  CHECK(files[0].name == "tune-01-C000.bin");
  CHECK(m.volumes[0].files->read(files[0]).bytes == Bytes(32, 0xC9));
}

TEST_CASE("Media: a .sid shows its title, tunes and addresses", "[media][music]") {
  devices::sid::SidFile tune;
  tune.version = 2;
  tune.load = tune.init = 0x1000;
  tune.play = 0x1003;
  tune.songs = 3;
  tune.name = "A Tune";
  tune.author = "J\xF6rg";
  tune.clock = 1;
  tune.model = 2;
  tune.data = Bytes(64, 0x60);
  const auto m = open(devices::sid::write_psid(tune), "tune.sid", "sid");
  CHECK(m.problem.empty());
  CHECK(fact(m, "title") == "A Tune");
  CHECK(fact(m, "author") == "J\xC3\xB6rg");
  CHECK(fact(m, "tunes") == "3, starting with 1");
  CHECK(fact(m, "clock") == "PAL");
  CHECK(fact(m, "SID") == "8580");
  CHECK(fact(m, "plays at") == "&1003");
  REQUIRE(m.volumes.size() == 1);
  CHECK(m.volumes[0].files->list().at(0).name == "memory-1000.bin");
}

TEST_CASE("Media: a .vgm shows its chips and its length", "[media][music]") {
  devices::vgm::Build build;
  build.ay_clock = 1'773'400;
  devices::vgm::put_write(build.commands, devices::vgm::Chip::Ay, 8, 15);
  build.total_samples = 61 * devices::vgm::kSampleRate;
  devices::vgm::put_wait(build.commands, build.total_samples);
  build.tag.title = "A Tune";
  const auto m = open(devices::vgm::build(build), "tune.vgm", "vgm");
  CHECK(m.problem.empty());
  CHECK(fact(m, "title") == "A Tune");
  CHECK(fact(m, "chips") == "AY at 1.773 MHz");
  CHECK(fact(m, "length") == "1:01");
}

TEST_CASE("Media: a tracker's module that can't be read says so", "[media][music]") {
  Bytes image(300);
  std::ranges::copy(std::string_view("ProTracker 3.5"), image.begin());
  CHECK(open(image, "tune.pt3", "pt3").facts.size() + open(image, "tune.pt3", "pt3").problem.size() > 0);
  CHECK_FALSE(open(Bytes(20), "tune.pt2", "pt2").problem.empty());
  CHECK_FALSE(open(Bytes(20), "tune.stc", "stcmusic").problem.empty());
}

} // namespace vitrine

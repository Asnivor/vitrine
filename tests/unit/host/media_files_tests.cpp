// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "host/media/media_files.h"
#include "host/movie/movie.h"
#include "host/session.h"
#include "host/state/codec.h"

#include "support/temp_path.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <filesystem>
#include <fstream>

using namespace vitrine;
using Catch::Matchers::ContainsSubstring;

namespace {

host::Session make_session() {
  const auto* f = cores::find_core("testcore");
  REQUIRE(f != nullptr);
  return host::Session(*f, emu::SettingsValues(f->sync_schema()), emu::SettingsValues(f->settings_schema()));
}

std::filesystem::path temp_dir() {
  auto dir = vitrine::test::temp_path("vitrine_media_files_tests");
  std::filesystem::create_directories(dir);
  return dir;
}

void write(const std::filesystem::path& p, std::span<const std::byte> data) {
  std::ofstream out(p, std::ios::binary);
  out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
}

std::vector<std::byte> bytes(std::initializer_list<int> v) {
  std::vector<std::byte> out;
  for (const int b : v) {
    out.push_back(static_cast<std::byte>(b));
  }
  return out;
}

} // namespace

TEST_CASE("A zip's media for a slot come out in name order with archive paths", "[host][media]") {
  const auto dir = temp_dir();
  host::ZipWriter zip;
  zip.add("side b.tap", bytes({2, 2}), true);
  zip.add("docs/readme.txt", bytes({'h', 'i'}), true);
  zip.add("side a.tap", bytes({1, 1}), false);
  const auto archive = dir / "game.zip";
  write(archive, zip.finish());

  auto s = make_session();
  const auto* bay = s.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  CHECK(host::media_slot_for(archive, *bay) == 0u);
  const auto files = host::read_media_files(archive, *bay, 0);
  REQUIRE(files.size() == 2);  // the .txt is not for the tape slot
  CHECK(files[0].name == "side a.tap");
  CHECK(files[1].name == "side b.tap");
  CHECK(files[0].path.ends_with("game.zip|side a.tap"));
  CHECK(files[1].data == std::vector<std::uint8_t>{2, 2});
  CHECK(host::read_media_path(files[1].path) == std::vector<std::uint8_t>{2, 2});

  const auto plain = dir / "plain.tap";
  write(plain, bytes({7}));
  CHECK(host::read_media_files(plain, *bay, 0).front().data == std::vector<std::uint8_t>{7});

  host::ZipWriter other;
  other.add("notes.txt", bytes({'x'}), true);
  const auto none = dir / "none.zip";
  write(none, other.finish());
  CHECK_FALSE(host::media_slot_for(none, *bay).has_value());
  CHECK_THROWS_WITH(host::read_media_files(none, *bay, 0), ContainsSubstring("nothing the Tape slot takes"));
}

TEST_CASE("A movie finds media inside a zip beside it", "[host][media]") {
  const auto dir = temp_dir() / "movie";
  std::filesystem::create_directories(dir);
  host::ZipWriter zip;
  zip.add("one.tap", bytes({1, 2, 3}), true);
  const auto archive = dir / "set.zip";
  write(archive, zip.finish());

  auto rec = make_session();
  const auto* bay = rec.core().service<emu::MediaBay>();
  auto files = host::read_media_files(archive, *bay, 0);
  rec.insert_media(0, std::move(files[0].data), files[0].name, files[0].path);
  rec.start_recording("tester");
  const auto movie = host::Movie::from_bytes(rec.movie()->movie().to_bytes());
  REQUIRE(movie.media.size() == 1);
  CHECK(movie.media[0].path.ends_with("set.zip|one.tap"));

  // The archive moved: found beside the movie by its name and entry.
  auto moved = movie;
  moved.media[0].path = "Z:/gone/set.zip|one.tap";
  auto pb = make_session();
  CHECK_NOTHROW(pb.start_playback(moved, host::file_media_resolver(dir)));
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// HVSC's song lengths: the database's lines, a file found by its MD5, and the database found in HVSC's tree
// (its DOCUMENTS folder) by the track list.

#include "common/md5.h"
#include "jukebox/song_lengths.h"
#include "jukebox/track.h"

#include "support/temp_path.h"

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

// A two-song PSID (its bytes are all that matter here: the database keys the whole file).
std::vector<std::uint8_t> tune() {
  std::vector<std::uint8_t> f(0x7C, 0);
  std::memcpy(f.data(), "PSID", 4);
  f[5] = 2;
  f[7] = 0x7C;
  f[8] = 0x10;
  f[0x0F] = 2;
  f[0x11] = 1;
  std::memcpy(f.data() + 0x16, "Lengths", 7);
  f.insert(f.end(), {0x60, 0x60, 0x60, 0x60});
  return f;
}

} // namespace

TEST_CASE("Song lengths: HVSC's database lines", "[jukebox][songlengths]") {
  const auto file = tune();
  const auto md5 = md5_hex(std::as_bytes(std::span(file)));
  const std::string text = "[Database]\r\n; /MUSICIANS/X/Test.sid\r\n" + md5 +
                           "=1:02 0:03.500 0:01(G)\r\nnot a line\n; /Other.sid\n0123456789abcdef0123456789abcdef=9:59\n";
  const auto db = jukebox::SongLengths::parse(text);
  CHECK(db.size() == 2);
  const auto ms = db.find(file);
  REQUIRE(ms.has_value());
  CHECK(*ms == std::vector<std::uint32_t>{62'000, 3'500, 1'000});
  auto other = file;
  other.back() ^= 1;
  CHECK_FALSE(db.find(other).has_value());
}

TEST_CASE("Song lengths: the track list finds HVSC's DOCUMENTS folder", "[jukebox][songlengths]") {
  const auto root = vitrine::test::temp_path("vitrine_song_lengths_test");
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root / "DOCUMENTS");
  std::filesystem::create_directories(root / "MUSICIANS" / "X");
  const auto file = tune();
  const auto path = root / "MUSICIANS" / "X" / "Test.sid";
  {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
    std::ofstream db(root / "DOCUMENTS" / "Songlengths.md5", std::ios::binary);
    db << "[Database]\n; /MUSICIANS/X/Test.sid\n" << md5_hex(std::as_bytes(std::span(file))) << "=0:10 2:00.020\n";
  }
  const auto tracks = jukebox::tracks_in(path);
  REQUIRE(tracks.has_value());
  REQUIRE(tracks->size() == 2);
  CHECK((*tracks)[0].length_frames == 500);
  CHECK((*tracks)[1].length_frames == 6001);
  CHECK((*tracks)[1].song == 1);
  std::filesystem::remove_all(root);
}

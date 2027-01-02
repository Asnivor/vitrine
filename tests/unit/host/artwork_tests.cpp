// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/artwork/artwork_service.h"

#include <catch2/catch_test_macros.hpp>

using namespace vitrine::host;

TEST_CASE("ZXInfo's filecheck gives the entry id, or nothing", "[host][artwork]") {
  CHECK(parse_zxinfo_filecheck(R"({"entry_id":"0004849","title":"Starbike"})") == std::optional<std::string>("0004849"));
  CHECK_FALSE(parse_zxinfo_filecheck(R"({"error":"not found"})").has_value());
  CHECK_FALSE(parse_zxinfo_filecheck("not json").has_value());
}

TEST_CASE("ZXInfo's entry gives the front inlay, the media scans and the loading screen", "[host][artwork]") {
  const auto e = parse_zxinfo_entry(R"({"_source":{"title":"Starbike","originalYearOfRelease":1984,
    "publishers":[{"name":"The Edge"}],
    "additionalDownloads":[
      {"path":"/zxdb/sinclair/entries/0004849/Starbike.jpg","type":"Inlay - Front"},
      {"path":"/pub/sinclair/screens/load/s/scr/Starbike.scr","type":"Loading screen"},
      {"path":"/zxdb/sinclair/entries/0004849/Starbike(EN).pdf","type":"Instructions"},
      {"path":"/zxdb/sinclair/entries/0004849/Starbike_SideA.jpg","type":"Media scan"},
      {"path":"/zxdb/sinclair/entries/0004849/Starbike_SideB.jpg","type":"Media scan"}]}})");
  CHECK(e.title == "Starbike");
  CHECK(e.publisher == "The Edge");
  CHECK(e.year == 1984);
  CHECK(e.inlay_paths == std::vector<std::string>{"/zxdb/sinclair/entries/0004849/Starbike.jpg"});
  CHECK(e.scan_paths == std::vector<std::string>{"/zxdb/sinclair/entries/0004849/Starbike_SideA.jpg",
                                                 "/zxdb/sinclair/entries/0004849/Starbike_SideB.jpg"});
  CHECK(e.loading_screen_path == "/pub/sinclair/screens/load/s/scr/Starbike.scr");
}

// Robocop's entry, cut down: the original (Ocean, tape and +3 disk) and The Hit Squad's re-release,
// whose pictures carry "(HitSquad)" in their names.
constexpr const char* kRobocop = R"({"_source":{"title":"RoboCop","originalYearOfRelease":1988,
  "publishers":[{"name":"Ocean Software Ltd"}],
  "releases":[
    {"releaseSeq":0,"publishers":[{"name":"Ocean Software Ltd"}],
     "files":[{"path":"/pub/sinclair/games/r/RoboCop.dsk.zip"},{"path":"/pub/sinclair/games/r/RoboCop.tzx.zip"}]},
    {"releaseSeq":3,"publishers":[{"name":"The Hit Squad"}],
     "files":[{"path":"/pub/sinclair/games/r/RoboCop(TheHitSquad).tzx.zip"}]}],
  "md5hash":[
    {"archive":"RoboCop.dsk.zip","filename":"Robocop.dsk","md5":"c21386188f1dc57724af5973df39e9e1"},
    {"archive":"RoboCop(TheHitSquad).tzx.zip","filename":"Robocop - Side 1 (The Hit Squad).tzx","md5":"50b9"}],
  "additionalDownloads":[
    {"path":"/zxdb/sinclair/entries/0004179/RoboCop.jpg","type":"Inlay - Front"},
    {"path":"/zxdb/sinclair/entries/0004179/RoboCop_Front.jpg","type":"Inlay - Front"},
    {"path":"/zxdb/sinclair/entries/0004179/RoboCop_Back.jpg","type":"Inlay - Back"},
    {"path":"/zxdb/sinclair/entries/0004179/RoboCop_Media.jpg","type":"Media scan"},
    {"path":"/zxdb/sinclair/entries/0004179/RoboCop_Media_3.jpg","type":"Media scan"},
    {"path":"/zxdb/sinclair/entries/0004179/RoboCop(HitSquad).jpg","type":"Inlay - Front"},
    {"path":"/zxdb/sinclair/entries/0004179/RoboCop(HitSquad)_Media.jpg","type":"Media scan"}]}})";

TEST_CASE("A file's release picks its own inlays and media scans", "[host][artwork]") {
  const auto original = parse_zxinfo_entry(kRobocop, "c21386188f1dc57724af5973df39e9e1");
  CHECK(original.release == 0);
  CHECK(original.inlay_paths == std::vector<std::string>{"/zxdb/sinclair/entries/0004179/RoboCop.jpg",
                                                         "/zxdb/sinclair/entries/0004179/RoboCop_Front.jpg"});
  CHECK(original.scan_paths == std::vector<std::string>{"/zxdb/sinclair/entries/0004179/RoboCop_Media.jpg",
                                                        "/zxdb/sinclair/entries/0004179/RoboCop_Media_3.jpg"});
  const auto hit_squad = parse_zxinfo_entry(kRobocop, "50b9");
  CHECK(hit_squad.release == 3);
  CHECK(hit_squad.inlay_paths == std::vector<std::string>{"/zxdb/sinclair/entries/0004179/RoboCop(HitSquad).jpg"});
  CHECK(hit_squad.scan_paths ==
        std::vector<std::string>{"/zxdb/sinclair/entries/0004179/RoboCop(HitSquad)_Media.jpg"});
  CHECK(parse_zxinfo_entry(kRobocop).inlay_paths.size() == 2u);  // no MD5: the original's
}

TEST_CASE("The box art is a single panel rather than an unfolded inlay", "[host][artwork]") {
  CHECK(pick_inlay({{"RoboCop.jpg", {}, 2823, 1150}, {"RoboCop_Front.jpg", {}, 1580, 1900}}) == 1u);
  CHECK(pick_inlay({{"Wide.jpg", {}, 2823, 1150}}) == 0u);
  CHECK_FALSE(pick_inlay({}).has_value());
}

TEST_CASE("A tape's side picks its media scan", "[host][artwork]") {
  const std::vector<Artwork::Scan> scans{{"Robocop_SideA.jpg", {}}, {"Robocop_SideB.jpg", {}}};
  CHECK(pick_media_scan(scans, "Robocop - Side B.tzx", MediaShape::Cassette) == 1u);
  CHECK(pick_media_scan(scans, "Robocop - Side A.tzx", MediaShape::Cassette) == 0u);
  CHECK(pick_media_scan(scans, "Robocop.tzx", MediaShape::Cassette) == 0u);
}

TEST_CASE("Tapes and disks each get the scan of their own shape", "[host][artwork]") {
  // Robocop's entry: three cassettes and the +3 disk (Spectrum Computing's sizes)
  const std::vector<Artwork::Scan> scans{{"RoboCop_Media.jpg", {}, 1000, 640},
                                         {"RoboCop_Media_2.jpg", {}, 1000, 640},
                                         {"RoboCop_Media_3.jpg", {}, 560, 700},
                                         {"RoboCop(HitSquad)_Media.jpg", {}, 1000, 640}};
  CHECK(scan_shape(scans[0]) == MediaShape::Cassette);
  CHECK(scan_shape(scans[2]) == MediaShape::Disk);
  CHECK(pick_media_scan(scans, "Robocop.tzx", MediaShape::Cassette) == 0u);
  CHECK(pick_media_scan(scans, "Robocop.dsk", MediaShape::Disk) == 2u);
  const std::vector<Artwork::Scan> tapes_only{scans[0], scans[1]};
  CHECK_FALSE(pick_media_scan(tapes_only, "Robocop.dsk", MediaShape::Disk).has_value());
  CHECK(pick_media_scan({{"Square.jpg", {}, 900, 900}}, "x.dsk", MediaShape::Disk) == 0u);  // a 3.5" disk
}

TEST_CASE("Box art is looked up where a machine's is", "[host][artwork]") {
  const auto spectrum = artwork_query("zxspectrum", "abc", "Game.tap");
  REQUIRE(spectrum.has_value());
  CHECK(spectrum->source == ArtworkQuery::Source::ZxInfo);
  CHECK(spectrum->md5 == "abc");
  CHECK(artwork_query("c64", "abc", "Game.d64")->system == "Commodore - 64");
  CHECK(artwork_query("amstradcpc", "abc", "Game.dsk")->system == "Amstrad - CPC");
  CHECK(artwork_query("amstradcpc", "abc", "Game.CPR")->system == "Amstrad - GX4000");
  CHECK(artwork_query("amstradcpc", "abc", "Game.CPR")->name == "Game.CPR");
  CHECK_FALSE(artwork_query("bbcmicro", "abc", "Game.ssd").has_value());
}

TEST_CASE("Picture sizes come from JPEG and PNG headers", "[host][artwork]") {
  // a PNG's signature and IHDR: 640 x 480
  const std::vector<std::uint8_t> png{0x89, 'P', 'N', 'G', 13, 10, 26, 10, 0, 0, 0, 13, 'I', 'H', 'D', 'R',
                                      0,    0,   2,   0x80, 0,  0,  1,  0xE0};
  CHECK(image_size(png) == std::pair{640, 480});
  // a JPEG: SOI, an APP0 of 16 bytes, then SOF0 with height 700 and width 560
  std::vector<std::uint8_t> jpeg{0xFF, 0xD8, 0xFF, 0xE0, 0, 16};
  jpeg.resize(jpeg.size() + 14, 0);
  for (const int b : {0xFF, 0xC0, 0, 17, 8, 0x02, 0xBC, 0x02, 0x30, 3}) {
    jpeg.push_back(static_cast<std::uint8_t>(b));
  }
  CHECK(image_size(jpeg) == std::pair{560, 700});
  CHECK_FALSE(image_size(std::vector<std::uint8_t>{1, 2, 3, 4}).has_value());
}

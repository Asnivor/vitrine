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

TEST_CASE("ZXInfo's entry gives the front inlay and the media scans", "[host][artwork]") {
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
  CHECK(e.inlay_path == "/zxdb/sinclair/entries/0004849/Starbike.jpg");
  CHECK(e.scan_paths == std::vector<std::string>{"/zxdb/sinclair/entries/0004849/Starbike_SideA.jpg",
                                                 "/zxdb/sinclair/entries/0004849/Starbike_SideB.jpg"});
}

TEST_CASE("A tape's side picks its media scan", "[host][artwork]") {
  const std::vector<Artwork::Scan> scans{{"Robocop_SideA.jpg", {}}, {"Robocop_SideB.jpg", {}}};
  CHECK(pick_media_scan(scans, "Robocop - Side B.tzx") == 1);
  CHECK(pick_media_scan(scans, "Robocop - Side A.tzx") == 0);
  CHECK(pick_media_scan(scans, "Robocop.tzx") == 0);
}

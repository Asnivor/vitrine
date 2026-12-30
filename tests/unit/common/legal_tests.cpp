// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/legal.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

using namespace vitrine;

namespace {

std::string read(const char* name) {
  std::ifstream in(std::filesystem::path(VITRINE_SOURCE_DIR) / name, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}

} // namespace

TEST_CASE("The notices the GPL asks a program with an interface to show are there", "[licences]") {
  std::string all;
  for (const auto& line : legal::notice()) {
    all += line + "\n";
  }
  for (const char* part : {"Copyright (C)", "NO WARRANTY", "redistribute", "GNU General Public License", "LICENSE",
                           "THIRD-PARTY-NOTICES.md"}) {
    INFO(part);
    CHECK(all.find(part) != std::string::npos);
  }
}

TEST_CASE("A table of components becomes rows, without its Markdown", "[licences]") {
  const auto rows =
      legal::third_party("# Title\n\nWords.\n\n## Vendored `source`\n\n| Component | Upstream | Licence |\n"
                         "|---|---|---|\n| **One** | [its home](https://a.example) `x.c` | MIT |\r\n"
                         "| Two \\| three |  | ISC |\n\n## Libraries\n\n| Component | Licence |\n|---|---|\n"
                         "| Three | zlib |");
  REQUIRE(rows.size() == 3);
  CHECK(rows[0].heading == "Vendored source");
  CHECK(rows[0].title == "One");
  CHECK(rows[0].text == "Upstream: its home x.c\nLicence: MIT");
  CHECK(rows[1].heading.empty());
  CHECK(rows[1].title == "Two | three");
  CHECK(rows[1].text == "Licence: ISC");
  CHECK(rows[2].heading == "Libraries");
  CHECK(rows[2].text == "Licence: zlib");
}

TEST_CASE("The About window's texts hold the licence and every component", "[licences]") {
  const auto licence = legal::paragraphs(read("LICENSE"));
  REQUIRE(licence.size() > 100);
  CHECK(licence.front().text.find("GNU GENERAL PUBLIC LICENSE\n") != std::string::npos);

  const auto notices = read("THIRD-PARTY-NOTICES.md");
  const auto rows = legal::third_party(notices);
  CHECK(rows.size() > 500);
  CHECK(std::ranges::none_of(rows, [](const legal::Row& row) { return row.title.empty() || row.text.empty(); }));
  // what these licences ask to have said in so many words
  for (const char* words : {"The FreeType Project (www.freetype.org)", "the work of the Independent JPEG Group",
                            "Dean Beeler, Jerome Fisher, Sergey V. Mikayev"}) {
    INFO(words);
    CHECK(std::ranges::any_of(rows, [&](const legal::Row& row) { return row.text.find(words) != std::string::npos; }));
  }
}

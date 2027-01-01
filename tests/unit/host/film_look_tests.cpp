// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/video/film_look.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

using vitrine::emu::SettingsValues;
using vitrine::host::FilmLook;
using Catch::Matchers::ContainsSubstring;
namespace fs = std::filesystem;

namespace {

struct TempDir {
  fs::path path;
  TempDir() {
    std::random_device rd;
    path = fs::temp_directory_path() / ("vitrine-film-look-" + std::to_string(rd()));
    fs::create_directories(path);
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
};

} // namespace

TEST_CASE("Film looks save and reload by name", "[host][film-look]") {
  TempDir dir;
  const auto path = dir.path / "looks.json";
  FilmLook look;
  look.width = 2560;
  look.height = 1440;
  look.style = "sharp";

  vitrine::host::save_film_look(path, "cinema", look);
  const SettingsValues loaded = vitrine::host::load_film_look(path, "cinema");

  CHECK(vitrine::host::film_look(loaded) == look);
}

TEST_CASE("Saved film look rejects unknown names and keys", "[host][film-look]") {
  TempDir dir;
  const auto path = dir.path / "looks.json";
  const FilmLook look;
  vitrine::host::save_film_look(path, "cinema", look);

  CHECK_THROWS_WITH(vitrine::host::load_film_look(path, "missing"),
                    ContainsSubstring("unknown saved film look 'missing'"));

  {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << R"({"cinema":{"width":2560,"future_option":1}})";
  }
  CHECK_THROWS_WITH(vitrine::host::load_film_look(path, "cinema"),
                    ContainsSubstring("unknown saved film look key 'future_option'"));
}

TEST_CASE("Hand-written film settings win over a saved look", "[host][film-look]") {
  TempDir dir;
  const auto path = dir.path / "looks.json";
  FilmLook saved;
  saved.width = 2560;
  saved.height = 1440;
  vitrine::host::save_film_look(path, "cinema", saved);

  const SettingsValues base = vitrine::host::film_values(FilmLook{});
  const SettingsValues loaded = vitrine::host::load_film_look(path, "cinema");
  const std::vector<std::string> hand = {"width=3840", "style=rounded"};
  const SettingsValues merged = vitrine::host::merge_film_values(base, &loaded, hand);
  const FilmLook result = vitrine::host::film_look(merged);

  CHECK(result.width == 3840);
  CHECK(result.height == 1440);
  CHECK(result.style == "rounded");
}

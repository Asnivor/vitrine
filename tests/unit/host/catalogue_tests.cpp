// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The documentation site's data (site/catalogue.json) and docs/machines.md are made from what the cores say, and must
// say what the cores do.

#include "cores/registry.h"
#include "host/catalogue/catalogue.h"

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

using namespace vitrine;
using Json = nlohmann::ordered_json;

namespace {

std::string read(const char* path) {
  std::ifstream in(std::filesystem::path(VITRINE_SOURCE_DIR) / path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

constexpr const char* kHowTo =
    "run: vitrine-cli catalogue site/catalogue.json, then python tools/site/build.py --machines";

} // namespace

TEST_CASE("The site's catalogue is what the cores say", "[catalogue]") {
  std::map<std::string, Json> kept;
  auto file = Json::parse(read("site/catalogue.json"));
  for (auto& system : file.at("systems")) {
    system.erase("slots"); // known only where the firmware is
    kept[system.at("id").get<std::string>()] = system;
  }
  std::size_t shown = 0;
  for (const auto* core : cores::all_cores()) {
    if (!core->info().on_launcher) {
      continue;
    }
    ++shown;
    INFO(core->info().id << ": " << kHowTo);
    const auto at = kept.find(core->info().id);
    REQUIRE(at != kept.end());
    // through text, so that a number is of the same kind on both sides
    CHECK(at->second.dump() == Json::parse(host::catalogue_entry(*core).dump()).dump());
  }
  INFO(kHowTo);
  CHECK(kept.size() == shown);
}

// Code that came whole from elsewhere keeps its own folders, which the README at its top describes.
TEST_CASE("Every folder of sources has a README", "[catalogue]") {
  namespace fs = std::filesystem;
  const fs::path root = fs::path(VITRINE_SOURCE_DIR) / "src";
  const auto has_sources = [](const fs::path& folder) {
    for (const auto& file : fs::directory_iterator(folder)) {
      const fs::path kind = file.path().extension();
      if (kind == ".cpp" || kind == ".h" || kind == ".cc" || kind == ".hh" || kind == ".hpp") {
        return true;
      }
    }
    return false;
  };
  std::string without;
  for (auto it = fs::recursive_directory_iterator(root); it != fs::recursive_directory_iterator(); ++it) {
    if (!it->is_directory()) {
      continue;
    }
    const fs::path& folder = it->path();
    const fs::path name = folder.filename();
    if (name == "tests") {
      it.disable_recursion_pending();
      continue;
    }
    if (has_sources(folder) && folder != root / "cores" && !fs::exists(folder / "README.md")) {
      without += "\n" + fs::relative(folder, root).generic_string();
    }
    if (name == "vamiga" || name == "moira" || name == "nanoboyadvance") {
      it.disable_recursion_pending();
    }
  }
  INFO(without);
  CHECK(without.empty());
}

// A file that no CMakeLists.txt names is never compiled, and nothing else would tell. Names that begin with "zz_" are
// somebody's own trials.
TEST_CASE("Every file of tests is built", "[catalogue]") {
  namespace fs = std::filesystem;
  std::string lists;
  std::vector<fs::path> files;
  for (const char* const tree : {"src", "tests"}) {
    const fs::path root = fs::path(VITRINE_SOURCE_DIR) / tree;
    for (auto it = fs::recursive_directory_iterator(root); it != fs::recursive_directory_iterator(); ++it) {
      const std::string name = it->path().filename().string();
      if (it->is_directory() && (name == "data" || name == "roms")) {
        it.disable_recursion_pending();
      } else if (name == "CMakeLists.txt") {
        std::ifstream list(it->path());
        lists.append(std::istreambuf_iterator<char>(list), {});
      } else if (name.ends_with("_tests.cpp") && !name.starts_with("zz_")) {
        files.push_back(it->path());
      }
    }
  }
  std::string missing;
  for (const fs::path& file : files) {
    const std::string place = (file.parent_path().filename() / file.filename()).generic_string();
    if (lists.find(place) == std::string::npos) {
      missing += "\n" + file.generic_string();
    }
  }
  INFO(missing);
  CHECK(files.size() > 500);
  CHECK(missing.empty());
}

TEST_CASE("docs/machines.md names every system and model", "[catalogue]") {
  const auto page = read("docs/machines.md");
  for (const auto* core : cores::all_cores()) {
    if (!core->info().on_launcher) {
      continue;
    }
    const auto entry = host::catalogue_entry(*core);
    INFO(core->info().id << ": " << kHowTo);
    CHECK(page.find(core->info().system) != std::string::npos);
    for (const auto& model : entry.at("models")) {
      INFO(model.at("name"));
      CHECK(page.find(model.at("name").get<std::string>()) != std::string::npos);
    }
  }
}

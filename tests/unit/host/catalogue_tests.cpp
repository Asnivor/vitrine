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

// A folder below another one with sources and a README is part of what that README describes.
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
    if (folder.filename() == "tests" || (has_sources(folder) && fs::exists(folder / "README.md"))) {
      it.disable_recursion_pending();
    } else if (has_sources(folder) && folder != root / "cores") {
      const fs::path above = fs::relative(folder, root);
      const bool described = *above.begin() == "media"; // one README for all of its folders
      if (!described) {
        without += "\n" + above.generic_string();
      }
    }
  }
  INFO(without);
  CHECK(without.empty());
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

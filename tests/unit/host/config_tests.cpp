// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/config.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

using vitrine::host::Config;
using Catch::Matchers::ContainsSubstring;
namespace fs = std::filesystem;

namespace {

// A fresh directory per test, removed afterwards.
struct TempDir {
  fs::path path;
  TempDir() {
    std::random_device rd;
    path = fs::temp_directory_path() / ("vitrine-test-" + std::to_string(rd()));
    fs::create_directories(path);
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
};

const vitrine::emu::SettingsSchema& schema() {
  static const vitrine::emu::SettingsSchema s = [] {
    vitrine::emu::SettingsSchema x;
    x.add_int("ram_kb", "RAM", "", 64, 1, 1024);
    x.add_bool("turbo", "Turbo", "", false);
    return x;
  }();
  return s;
}

} // namespace

TEST_CASE("Config returns fallbacks for missing keys", "[host][config]") {
  const Config c;
  CHECK(c.get_int("audio/buffer_ms", 80) == 80);
  CHECK(c.get_bool("video/integer_scaling", true));
  CHECK(c.get_string("launcher/last_core", "none") == "none");
  CHECK(c.get_string_map("cores/x/bindings").empty());
}

TEST_CASE("Config saves and reloads every value type", "[host][config]") {
  TempDir dir;
  const auto file = dir.path / "sub" / "config.json";
  {
    Config c;
    c.set_int("audio/buffer_ms", 64);
    c.set_bool("window/fullscreen", true);
    c.set_string("launcher/last_core", "testcore");
    c.set_string_map("cores/testcore/bindings", {{"P1 Up", "Up, Pad1 Up"}});
    c.set_string_list("recent", {"a", "b"});
    c.save(file);  // creates the directory
  }
  Config c;
  CHECK(c.load(file).empty());
  CHECK(c.get_int("audio/buffer_ms", 0) == 64);
  CHECK(c.get_bool("window/fullscreen", false));
  CHECK(c.get_string("launcher/last_core", "") == "testcore");
  CHECK(c.get_string_map("cores/testcore/bindings").at("P1 Up") == "Up, Pad1 Up");
  CHECK(c.get_string_list("recent") == std::vector<std::string>{"a", "b"});
  CHECK_FALSE(fs::exists(dir.path / "sub" / "config.json.tmp"));
}

TEST_CASE("Config keeps only the settings that were changed", "[host][config]") {
  TempDir dir;
  const auto file = dir.path / "config.json";
  std::ofstream(file) << R"({"version": 1, "devices": {"ram_kb": 128, "turbo": false}, "other": {"x": 1}})";
  Config c;
  CHECK(c.load(file).empty());
  std::vector<std::string> problems;
  c.set_settings("devices", c.get_settings("devices", schema(), &problems));
  c.save(file);
  CHECK(problems.empty());
  Config again;
  CHECK(again.load(file).empty());
  CHECK(again.get_int("devices/ram_kb", 0) == 128);
  CHECK_FALSE(again.contains("devices/turbo")); // as the default is, so a new default will count
  auto values = again.get_settings("devices", schema());
  CHECK_FALSE(values.get_bool("turbo"));
  values.set("ram_kb", std::int64_t{64}); // back to the default
  again.set_settings("devices", values);
  CHECK_FALSE(again.contains("devices/ram_kb"));
  CHECK(again.contains("devices"));
  CHECK(again.get_int("other/x", 0) == 1);
}

TEST_CASE("Config sets a corrupt file aside instead of failing", "[host][config]") {
  TempDir dir;
  const auto file = dir.path / "config.json";
  std::ofstream(file) << "{ this is not json";
  Config c;
  CHECK_THAT(c.load(file), ContainsSubstring("could not be read"));
  CHECK(fs::exists(dir.path / "config.json.corrupt"));
  CHECK(c.get_int("anything", 5) == 5);
}

TEST_CASE("Config treats a value of the wrong type as missing", "[host][config]") {
  Config c;
  c.set_string("audio/buffer_ms", "loud");
  CHECK(c.get_int("audio/buffer_ms", 80) == 80);
}

TEST_CASE("Config core settings survive schema drift without failing", "[host][config]") {
  Config c;
  c.set_string_map("cores/x/sync", {});  // make sure the parent path exists
  vitrine::emu::SettingsValues v(schema());
  v.set_assignment("ram_kb=256");
  c.set_settings("cores/x/sync", v);
  CHECK(c.get_settings("cores/x/sync", schema()) == v);

  // A newer build's option, and an out-of-range value: both reported and dropped.
  TempDir dir;
  const auto file = dir.path / "config.json";
  std::ofstream(file) << R"({"cores":{"x":{"sync":{"ram_kb":99999,"turbo":true,"future":1}}}})";
  REQUIRE(c.load(file).empty());
  std::vector<std::string> problems;
  const auto loaded = c.get_settings("cores/x/sync", schema(), &problems);
  CHECK(loaded.get_int("ram_kb") == 64);  // default kept
  CHECK(loaded.get_bool("turbo"));
  CHECK(problems.size() == 2);
}

TEST_CASE("A reset empties the configuration and keeps the old one as a copy", "[host][config]") {
  const auto dir = std::filesystem::temp_directory_path() / "vitrine-config-reset";
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);
  const auto path = dir / "config.json";
  Config config;
  CHECK(config.reset(path).empty()); // no file yet, so no copy
  config.set_string("a/b", "mine");
  config.save(path);

  const auto copy = config.reset(path);
  CHECK_FALSE(config.contains("a/b"));
  CHECK(copy.parent_path() == dir);
  CHECK(copy != path);
  Config old;
  CHECK(old.load(copy).empty());
  CHECK(old.get_string("a/b", "") == "mine");
  std::filesystem::remove_all(dir);
}

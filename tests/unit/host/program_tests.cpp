// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// One running copy of a program, and the kinds of file it opens: neither touches the desktop's own.

#include "host/program/file_associations.h"
#include "host/program/single_instance.h"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <utility>

namespace fs = std::filesystem;
using vitrine::host::FileAssociations;
using vitrine::host::SingleInstance;
using State = FileAssociations::State;

namespace {

struct Folder {
  fs::path path = fs::temp_directory_path() /
                  ("vitrine-program-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  Folder() { fs::create_directories(path); }
  ~Folder() {
    std::error_code none;
    fs::remove_all(path, none);
  }
};

struct Store final : vitrine::host::ValueStore {
  std::map<std::pair<std::string, std::string>, std::string> values;
  [[nodiscard]] std::optional<std::string> get(const std::string& key, const std::string& name) const override {
    const auto it = values.find({key, name});
    return it != values.end() ? std::optional(it->second) : std::nullopt;
  }
  void set(const std::string& key, const std::string& name, const std::string& value) override {
    values[{key, name}] = value;
  }
  void remove(const std::string& key, const std::string& name) override { values.erase({key, name}); }
  void remove_key(const std::string& key) override {
    std::erase_if(values, [&](const auto& v) { return v.first.first == key || v.first.first.starts_with(key + "\\"); });
  }
};

} // namespace

TEST_CASE("Program: a second start hands its files to the first", "[desk][program]") {
  const Folder folder;
  {
    const SingleInstance first(folder.path);
    CHECK(first.first());
    CHECK_FALSE(first.take());
    const SingleInstance second(folder.path);
    REQUIRE_FALSE(second.first());
    CHECK(second.hand_over({folder.path / "a.d64", folder.path / fs::path(u8"b \u00e9.adf")}));
    const auto got = first.take();
    REQUIRE(got);
    REQUIRE(got->size() == 2);
    CHECK((*got)[1] == folder.path / fs::path(u8"b \u00e9.adf"));
    CHECK_FALSE(first.take());
    CHECK(second.hand_over({})); // only to the front
    REQUIRE(first.take().has_value());
  }
  const SingleInstance next(folder.path); // the lock went with the first
  CHECK(next.first());
}

TEST_CASE("Program: Windows' associations are taken one at a time and put back", "[desk][program]") {
  const auto store = std::make_shared<Store>();
  const std::string classes = "HKCU\\Software\\Classes\\";
  store->set(classes + ".adf", "", "Other.Amiga");
  store->set("HKLM\\Software\\Classes\\.tap", "", "Machine.Wide");
  const auto before = store->values;
  const auto all = vitrine::host::registry_associations(store, "C:\\V\\vitrine-media.exe");
  CHECK(all->state("d64") == State::Free);
  CHECK(all->state("adf") == State::Others);
  CHECK(all->state("tap") == State::Others);
  for (const auto* e : {"d64", "adf", "tap", "adf"}) { // one of them twice
    all->take(e);
    CHECK(all->state(e) == State::Ours);
  }
  CHECK(store->get(classes + "Vitrine.Media\\shell\\open\\command", "") == "\"C:\\V\\vitrine-media.exe\" \"%1\"");
  all->give_back("adf");
  CHECK(store->get(classes + ".adf", "") == "Other.Amiga");
  store->set(classes + ".d64", "", "Newer.Program"); // taken by another since
  all->give_back("d64");
  CHECK(store->get(classes + ".d64", "") == "Newer.Program");
  store->remove(classes + ".d64", "");
  all->give_back("tap");
  CHECK(all->state("tap") == State::Others);
  CHECK(store->values == before); // nothing of ours is left
  // the user's own pick in Explorer goes first
  store->set("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\.d64\\UserChoice", "ProgId", "X");
  all->take("d64");
  CHECK(all->state("d64") == State::Others);
}

TEST_CASE("Program: Linux's associations are files that go again with the last of them", "[desk][program]") {
  const Folder folder;
  {
    const auto all = vitrine::host::desktop_associations(folder.path, "/opt/vitrine/bin/vitrine-media");
    CHECK(all->state("d64") == State::Free);
    all->take("d64");
    all->take("adf");
  }
  const auto again = vitrine::host::desktop_associations(folder.path, "/opt/vitrine/bin/vitrine-media");
  CHECK(again->state("d64") == State::Ours);
  CHECK(again->state("adf") == State::Ours);
  again->give_back("d64");
  CHECK(again->state("d64") == State::Free);
  CHECK(fs::exists(folder.path / "applications" / "vitrine-media.desktop"));
  again->give_back("adf");
  CHECK_FALSE(fs::exists(folder.path / "applications" / "vitrine-media.desktop"));
  CHECK_FALSE(fs::exists(folder.path / "mime" / "packages" / "vitrine-media.xml"));
}

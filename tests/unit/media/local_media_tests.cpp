// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <functional>
#include <string>

// Real disks, which aren't in the repository: every one opens, and every file on it reads whole.

namespace vitrine {
namespace {

namespace fs = std::filesystem;

int read_all(const media::FilingSystem& files, const media::FileEntry* folder, int depth = 0) {
  int count = 0;
  for (const auto& e : files.list(folder)) {
    if (e.folder) {
      count += depth < 16 ? read_all(files, &e, depth + 1) : 0;
      continue;
    }
    INFO(e.name);
    const auto data = files.read(e);
    CHECK(data.problem.empty());
    CHECK(data.bad.empty());
    CHECK(data.bytes.size() == e.size);
    ++count;
  }
  return count;
}

void each_disk(const char* folder, const char* extension, const std::function<void(const media::Medium&)>& check) {
  const auto root = fs::path(VITRINE_SOURCE_DIR) / "tests/data/local" / folder;
  if (!fs::is_directory(root)) {
    SKIP("no local disks in " << root.string());
  }
  int disks = 0;
  for (const auto& f : fs::directory_iterator(root)) {
    if (f.path().extension() == extension) {
      INFO(f.path().filename().string());
      const auto m = media::open_medium_file(f.path());
      // some of the collection's own files are cut short, and are said to be
      CHECK((m.problem.empty() || m.problem.find("cut short") != std::string::npos));
      check(m);
      ++disks;
    }
  }
  CHECK(disks > 0);
}

int files_on(const media::Medium& m) {
  int count = 0;
  for (const auto& v : m.volumes) {
    count += v.files != nullptr ? read_all(*v.files, nullptr) : 0;
  }
  return count;
}

} // namespace

TEST_CASE("Media: DMS disks unpack to whole Amiga disks (local)", "[media][local]") {
  each_disk("amiga/dms", ".dms", [](const media::Medium& m) {
    REQUIRE(m.sectors != nullptr);
    CHECK(m.sectors->size() == 901'120);
  });
}

TEST_CASE("Media: Opus Discovery disks give their files (local)", "[media][local]") {
  each_disk("zx/opus", ".opd", [](const media::Medium& m) { CHECK(files_on(m) >= 4); });
}

TEST_CASE("Media: Didaktik disks give their files (local)", "[media][local]") {
  each_disk("zx/d80", ".d80", [](const media::Medium& m) { CHECK(files_on(m) >= 6); });
}

TEST_CASE("Media: the UKNC's RT-11 disks give their files (local)", "[media][local]") {
  int found = 0;
  each_disk("uknc/disks", ".dsk", [&](const media::Medium& m) {
    if (!m.volumes.empty() && m.volumes[0].files != nullptr && m.volumes[0].files->name() == "RT-11") {
      found += files_on(m) != 0 ? 1 : 0;
    }
  });
  CHECK(found >= 10);
}

TEST_CASE("Media: SpartaDOS disks give their files (local)", "[media][local]") {
  int found = 0;
  each_disk("atari800/spartados", ".atr", [&](const media::Medium& m) {
    if (!m.volumes.empty() && m.volumes[0].files != nullptr && m.volumes[0].files->name().starts_with("SpartaDOS")) {
      found += files_on(m) != 0 ? 1 : 0;
    }
  });
  CHECK(found >= 20);
}

} // namespace vitrine

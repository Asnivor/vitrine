// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/state/save_ram_file.h"

#include "support/temp_path.h"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <system_error>
#include <vector>

using namespace vitrine;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

namespace {

using Bytes = std::vector<std::uint8_t>;

Bytes contents(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

struct Folder {
  fs::path path = test::temp_path("saveram.dir");
  fs::path file = path / "machine-cards.sav";
  Folder() { fs::create_directories(path); }
  ~Folder() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
  [[nodiscard]] std::set<Bytes> older() const {
    std::set<Bytes> all;
    if (fs::exists(path / "older")) {
      for (const auto& entry : fs::directory_iterator(path / "older")) {
        all.insert(contents(entry.path()));
      }
    }
    return all;
  }
};

} // namespace

TEST_CASE("Saved games: written once a game has done saving", "[saveramfile]") {
  const Folder folder;
  host::SaveRamFile file(folder.file);
  CHECK_FALSE(file.read());
  const auto start = host::SaveRamFile::Clock::time_point{};
  file.keep(Bytes{1}, false, start);
  CHECK_FALSE(fs::exists(folder.file));
  file.keep(Bytes{1, 2}, false, start + 2s); // it is still at it
  CHECK_FALSE(fs::exists(folder.file));
  file.keep(Bytes{1, 2}, false, start + 4s);
  CHECK(contents(folder.file) == Bytes{1, 2});

  // a clock's memory never stays the same
  for (std::uint8_t i = 0; i < 15; ++i) {
    file.keep(Bytes{i, 9}, false, start + 10s + i * 2s);
  }
  CHECK(contents(folder.file) == Bytes{1, 2});
  file.keep(Bytes{15, 9}, false, start + 40s);
  CHECK(contents(folder.file) == Bytes{15, 9});
  file.keep(Bytes{3}, true, start + 41s);
  CHECK(contents(folder.file) == Bytes{3});
  CHECK(folder.older().empty());

  host::SaveRamFile later(folder.file);
  CHECK(later.read() == Bytes{3});
}

TEST_CASE("Saved games: a step back leaves a copy of the newer ones", "[saveramfile]") {
  const Folder folder;
  host::SaveRamFile file(folder.file);
  file.keep(Bytes{1}, true);
  file.keep(Bytes{2}, true);
  file.going_back();
  file.keep(Bytes{1}, true);
  CHECK(contents(folder.file) == Bytes{1});
  CHECK(folder.older() == std::set<Bytes>{{2}});
  file.keep(Bytes{3}, true); // on from there: no step back any more
  CHECK(folder.older().size() == 1);

  // one that took nothing back
  file.going_back();
  file.keep(Bytes{3}, false);
  CHECK_FALSE(file.went_back());
  file.keep(Bytes{4}, true);
  CHECK(folder.older().size() == 1);

  // the oldest copies go
  for (std::uint8_t i = 0; i < host::SaveRamFile::kCopies + 5; ++i) {
    file.going_back();
    file.keep(Bytes{i, 0}, true);
  }
  CHECK(folder.older().size() == host::SaveRamFile::kCopies);
  CHECK_FALSE(folder.older().contains(Bytes{2}));
}

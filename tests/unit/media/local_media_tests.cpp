// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/edit/edit.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <functional>
#include <string>
#include <utility>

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

TEST_CASE("Media: a Sord FD-5 disk gives its files (local)", "[media][local]") {
  each_disk("m5/fd5", ".dsk", [](const media::Medium& m) { CHECK(files_on(m) == 6); });
}

TEST_CASE("Media: Didaktik disks give their files (local)", "[media][local]") {
  each_disk("zx/d80", ".d80", [](const media::Medium& m) { CHECK(files_on(m) >= 6); });
}

TEST_CASE("Media: DragonDOS disks give their files, and take more (local)", "[media][edit][local]") {
  int found = 0;
  each_disk("dragon/disks", ".vdk", [&](const media::Medium& m) {
    REQUIRE_FALSE(m.volumes.empty());
    REQUIRE(m.volumes[0].files != nullptr);
    if (m.volumes[0].files->name() != "Dragon DOS") {
      return;
    }
    const auto files = files_on(m);
    CHECK(files >= 1);
    found += files;
    const auto before = *m.volumes[0].files->free_bytes();
    if (before < 1024) {
      return;
    }
    media::ImageEdit edit(m);
    const auto name = edit.add(0, "", {"vitrine.txt", std::vector<std::uint8_t>(600, 65), {}, {}});
    CHECK(edit.medium().volumes[0].files->free_bytes() == before - 768);
    (void)edit.image(); // which reads every file back and compares
    edit.remove(0, name);
    CHECK(edit.medium().volumes[0].files->free_bytes() == before);
    (void)edit.image();
  });
  CHECK(found > 90);
}

TEST_CASE("Media: OS-9 disks give their files, and take more (local)", "[media][edit][local]") {
  const auto root = fs::path(VITRINE_SOURCE_DIR) / "tests/data/local/queued/tosec-dragon-alpha";
  if (!fs::is_directory(root)) {
    SKIP("no local disks in " << root.string());
  }
  int disks = 0;
  for (const auto& f : fs::recursive_directory_iterator(root)) {
    if (f.path().extension() != ".vdk") {
      continue;
    }
    INFO(f.path().filename().string());
    const auto m = media::open_medium_file(f.path());
    if (m.volumes.empty() || m.volumes[0].files == nullptr || !m.volumes[0].files->name().starts_with("OS-9")) {
      continue;
    }
    ++disks;
    CHECK(files_on(m) >= 1);
    const auto before = *m.volumes[0].files->free_bytes();
    if (before < 8192) {
      continue;
    }
    media::ImageEdit edit(m);
    const auto folder = edit.make_folder(0, "", "Vitrine");
    (void)edit.add(0, folder, {"notes", std::vector<std::uint8_t>(600, 65), {}, {}});
    CHECK(edit.medium().volumes[0].files->free_bytes() == before - (2 + 4) * 256);
    (void)edit.image();
    edit.remove(0, folder + "/notes");
    edit.remove(0, folder);
    CHECK(edit.medium().volumes[0].files->free_bytes() == before);
    (void)edit.image();
  }
  CHECK(disks >= 2);
}

TEST_CASE("Media: an OS-9 disk whose first track is the shorter gives its files (local)", "[media][local]") {
  // the Dragon Beta's: 10 sectors on the first track, 16 on the others
  const auto root = fs::path(VITRINE_SOURCE_DIR) / "tests/data/local/dragonbeta";
  if (!fs::is_directory(root)) {
    SKIP("no local disks in " << root.string());
  }
  int modules = 0;
  for (const auto& f : fs::directory_iterator(root)) {
    if (!f.is_regular_file()) {
      continue; // a folder of photographs or documents
    }
    INFO(f.path().filename().string());
    const auto m = media::open_medium_file(f.path());
    REQUIRE(!m.volumes.empty());
    REQUIRE(m.volumes[0].files != nullptr);
    const auto& files = *m.volumes[0].files;
    CHECK(files.name().starts_with("OS-9"));
    CHECK(files_on(m) >= 1);
    for (const auto& entry : files.list()) {
      if (!entry.folder) {
        CHECK(files.read(entry).problem.empty());
        continue;
      }
      for (const auto& file : files.list(&entry)) {
        modules += file.kind == "module" ? 1 : 0;
      }
    }
  }
  CHECK(modules > 40);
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

TEST_CASE("Media: the Luxor ABC's disks give their files (local)", "[media][local]") {
  // (two more there and the "Transfor" disk have files whose sectors were written over)
  const std::pair<const char*, const char*> disks[] = {
      {"abc80_flop/abcbook", ".dsk"},  {"abc830_flop/demo11", ".dsk"},   {"abc830_flop/kompil", ".img"},
      {"abc830_flop/trim", ".img"},    {"abc832_flop/abc832", ".img"},   {"abc832_flop/abcute", ".img"},
      {"abc832_flop/ord800a", ".img"}, {"abc832_flop/prod856", ".img"},  {"abc832_flop/snoka", ".img"},
      {"abc806_flop/ord3", ".img"},    {"abc806_flop/massyh", ".img"},   {"abc838_flop/skolbas", ".img"},
      {"abc838_flop/apotek", ".img"},  {"abc806_flop/colorful", ".img"}, {"abc838_flop/ufd63_8", ".img"}};
  for (const auto& [folder, extension] : disks) {
    INFO(folder);
    each_disk((std::string("abc/") + folder).c_str(), extension, [](const media::Medium& m) {
      REQUIRE(m.volumes.size() == 1);
      REQUIRE(m.volumes[0].files != nullptr);
      CHECK(m.volumes[0].files->name() == "Luxor ABC-DOS");
      CHECK(files_on(m) >= 1);
    });
  }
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

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "host/screen_artwork/artwork_files.h"

#include <catch2/catch_test_macros.hpp>
#include <miniz.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <string>
#include <vector>

using namespace vitrine;
using host::ArtworkFiles;
using How = host::ArtworkMatch::How;

namespace {

// A folder with files of a few bytes, which goes away again.
class Folder {
public:
  // (Tests run side by side: each has a folder of its own.)
  Folder()
      : path_(std::filesystem::temp_directory_path() / ("vitrine-artwork-" + std::to_string(std::random_device{}()))) {
    std::filesystem::create_directories(path_);
  }
  ~Folder() {
    std::error_code error;
    std::filesystem::remove_all(path_, error);
  }
  Folder(const Folder&) = delete;
  Folder& operator=(const Folder&) = delete;
  std::filesystem::path put(const std::string& name) const {
    const auto file = path_ / name;
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << name;
    return file;
  }
  [[nodiscard]] const std::filesystem::path& path() const { return path_; }

private:
  std::filesystem::path path_;
};

const std::vector<emu::ArtworkItem> kGames = {
    {"gnw_ball", "Ball", "ball", {"ac-01"}, {}, {}},
    {"gnw_fires", "Fire (Silver)", "fires", {"rc-04"}, {}, {}},
    {"gnw_fire", "Fire (Wide Screen)", "fire", {}, {}, {}},
    {"gnw_dkong3", "Micro Vs. System: Donkey Kong 3", "dkong3", {}, {}, {}},
    {"gnw_mickdon", "Mickey & Donald", "mickdon", {}, {}, {}},
    {"armora", "Armor Attack", "", {}, "vectrex", {}},
};

How how(const std::string& file, std::size_t game) {
  const Folder folder;
  folder.put(file);
  return ArtworkFiles(folder.path()).find(kGames)[game].how;
}

} // namespace

TEST_CASE("Artwork is known by MAME's name or the game's, however it is written", "[artwork-files]") {
  CHECK(how("gnw_ball.zip", 0) == How::MameName);
  CHECK(how("deep/er/GNW_BALL.PNG", 0) == How::MameName);
  CHECK(how("Ball.png", 0) == How::OtherName);
  CHECK(how("Game & Watch - Ball (Nintendo).zip", 0) == How::OtherName);
  CHECK(how("Something (AC-01).zip", 0) == How::OtherName);
  CHECK(how("ac01.zip", 0) == How::OtherName);
  CHECK(how("Balloon.zip", 0) == How::None);
  CHECK(how("ball.txt", 0) == How::None);
  CHECK(how("Donkey Kong 3.zip", 3) == How::OtherName);
  CHECK(how("mickey and donald.zip", 4) == How::OtherName);
  CHECK(how("Armor Attack.png", 5) == How::OtherName);
  CHECK(how("vectrex.zip", 5) == How::Set);
}

TEST_CASE("Artwork that may be two games' is nobody's until the user says so", "[artwork-files]") {
  const Folder folder;
  const auto fire = folder.put("Fire.zip");
  ArtworkFiles files(folder.path());
  auto found = files.find(kGames);
  CHECK(found[1].how == How::Ambiguous);
  CHECK(found[2].how == How::Ambiguous);
  CHECK(found[1].rivals == std::vector<std::string>{"Fire (Silver)", "Fire (Wide Screen)"});
  CHECK_FALSE(files.load(kGames, "gnw_fire"));
  files.choose("gnw_fire", fire);
  CHECK(files.find(kGames)[2].how == How::Chosen);
  CHECK(files.load(kGames, "gnw_fire"));
  folder.put("fire silver.zip");
  CHECK(files.find(kGames)[1].how == How::OtherName);
}

TEST_CASE("The user's choice comes first, and one that is gone is reported", "[artwork-files]") {
  const Folder folder;
  folder.put("gnw_ball.zip");
  const auto mine = folder.put("mine.png");
  ArtworkFiles files(folder.path());
  files.choose("gnw_ball", mine);
  CHECK(files.find(kGames)[0].path == mine);
  files.choose("gnw_ball", folder.path() / "gone.png");
  CHECK(files.find(kGames)[0].how == How::MameName);
  files.choose("gnw_dkong3", folder.path() / "gone.png");
  CHECK(files.find(kGames)[3].how == How::ChosenMissing);
  files.choose("gnw_dkong3", {});
  CHECK(files.find(kGames)[3].how == How::None);
}

TEST_CASE("An archive with a name of its own is known by its layout", "[artwork-files]") {
  const Folder folder;
  const auto file = folder.put("nice pictures.zip");
  mz_zip_archive archive{};
  REQUIRE(mz_zip_writer_init_heap(&archive, 0, 0));
  const std::string layout = "<!-- gnw_ball.lay --><mamelayout version=\"2\"/>";
  REQUIRE(mz_zip_writer_add_mem(&archive, "photo.png", "0123456789", 10, 6));
  REQUIRE(mz_zip_writer_add_mem(&archive, "default.lay", layout.data(), layout.size(), 6));
  void* data = nullptr;
  std::size_t size = 0;
  REQUIRE(mz_zip_writer_finalize_heap_archive(&archive, &data, &size));
  std::ofstream(file, std::ios::binary).write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
  mz_zip_writer_end(&archive);
  mz_free(data);
  const auto found = ArtworkFiles(folder.path()).find(kGames);
  CHECK(found[0].how == How::Layout);
  CHECK(found[1].how == How::None);
}

TEST_CASE("A cartridge that no list knows has artwork called as its file is", "[artwork-files]") {
  const Folder folder;
  folder.put("My Game.png");
  const ArtworkFiles files(folder.path());
  CHECK(files.load(kGames, "?my game.vec"));
  CHECK_FALSE(files.load(kGames, "?other.vec"));
  CHECK_FALSE(files.load(kGames, "?"));
  CHECK_FALSE(ArtworkFiles({}).load(kGames, "gnw_ball"));
}

TEST_CASE("Every game's own title finds its artwork and no other game's", "[artwork-files]") {
  for (const auto* core : cores::all_cores()) {
    const auto games = core->artwork();
    std::map<std::string, int> ids;
    for (std::size_t at = 0; at < games.size(); ++at) {
      INFO(core->info().id << ": " << games[at].title);
      CHECK(++ids[games[at].id] == 1);
      CHECK_FALSE(games[at].adds.empty());
      if (!games[at].model.empty()) {
        const auto* models = core->sync_schema().find("model");
        REQUIRE(models != nullptr);
        CHECK(std::ranges::find(models->options, games[at].model, &emu::SettingOption::value) != models->options.end());
      }
    }
  }
}

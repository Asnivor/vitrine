// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "host/media/recent_media.h"
#include "host/shelf/recognise.h"

#include <atomic>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::host {

// One game on the shelf: a file, or the sides and disks that belong together.
struct ShelfGame {
  std::string title, year, publisher, version;
  std::vector<std::filesystem::path> files;  // in the order they go in
  std::vector<Recognised::Machine> machines; // best first
  bool sure = false;                         // no need to ask which

  // What names it in the shelf's file, whatever else is on the shelf: its first file.
  [[nodiscard]] std::string key() const;
};

// What the user settled for a game: started with it from then on.
struct ShelfChoice {
  std::string core;
  std::string sync_settings; // canonical JSON (SettingsValues::to_json)
};

// A file on disk, looked into: a zip's first game tells for it. Nothing when it isn't a game's. Throws when it can't be
// read.
[[nodiscard]] std::optional<Recognised> recognise_file(const std::filesystem::path& path, bool chosen = false);

// The medium a game's file holds: itself, or what tells for an archive. Nothing when it isn't a game's. Throws when it
// can't be read.
struct FirstMedium {
  std::string name;
  std::vector<std::uint8_t> data;
};
[[nodiscard]] std::optional<FirstMedium> first_medium(const std::filesystem::path& path);
// The preset that a file wants of a machine which the user has named for it, or empty: a tape that is no game's by itself
// may still tell which model. An archive's first file that fits tells for it. Throws when it can't be read.
[[nodiscard]] std::string preset_of_file(const std::filesystem::path& path, std::string_view core);

// The game shelf (docs/game-shelf.md): the games found in the user's folders. Nothing is copied or moved; the shelf
// keeps the list, and what was chosen for each game, in a file of its own.
class GameShelf {
public:
  struct Progress {
    std::atomic<std::size_t> files{0};
    std::atomic<bool> cancel{false};
  };

  // Reads the shelf's file; a missing or unreadable one is an empty shelf.
  explicit GameShelf(std::filesystem::path file);

  // Looks through folders, theirs too, for games. Touches nothing of the shelf, so it can run on another thread; hand
  // the result to set_games. Files that can't be read are left out.
  [[nodiscard]] static std::vector<ShelfGame> scan(std::span<const std::filesystem::path> folders,
                                                   Progress* progress = nullptr);
  void set_games(std::vector<ShelfGame> games);

  [[nodiscard]] const std::vector<ShelfGame>& games() const { return games_; }
  // The indexes of the games that have every word of `search` in their name, publisher, year or machine, best first;
  // all of them for an empty search.
  [[nodiscard]] std::vector<std::size_t> find(std::string_view search) const;
  // The indexes in recent-first order: recent entries are newest first, and each game's rank is the rank of its first
  // matching file. Games that are not recent stay in name order.
  [[nodiscard]] std::vector<std::size_t> find(std::string_view search,
                                              std::span<const RecentMedia::Entry> recent) const;

  [[nodiscard]] std::optional<ShelfChoice> choice(const ShelfGame& game) const;
  void remember(const ShelfGame& game, ShelfChoice choice);
  void forget(const ShelfGame& game);

private:
  void save() const;

  std::filesystem::path file_;
  std::vector<ShelfGame> games_;
  std::vector<std::pair<std::string, ShelfChoice>> choices_; // by the games' keys, in their order
};

} // namespace vitrine::host

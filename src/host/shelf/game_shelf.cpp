// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/shelf/game_shelf.h"

#include "common/archive_reader.h"
#include "common/zip_reader.h"
#include "devices/storage/optical/cd_image/cd_image.h"
#include "host/media/media_files.h"
#include "host/media/media_set.h"
#include "host/state/codec.h"
#include "host/state/savestate_file.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <exception>
#include <fstream>
#include <map>
#include <span>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace vitrine::host {

namespace {

constexpr int kShelfVersion = 1;
constexpr std::uintmax_t kLargestZip = 64ull * 1024 * 1024; // a larger one is told by its folder and its entry's name

std::string utf8(const std::filesystem::path& path) {
  const auto u = path.generic_u8string();
  return {u.begin(), u.end()};
}

std::filesystem::path from_utf8(const std::string& text) {
  return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

std::string lower(std::string text) {
  std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return text;
}

std::string recent_key(const std::filesystem::path& path) {
  auto key = utf8(path.lexically_normal());
#ifdef _WIN32
  std::ranges::replace(key, '\\', '/');
  std::ranges::transform(key, key.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
#endif
  return key;
}

// A PlayStation disc's first sectors out of a compressed image or a cue sheet's track, where the file's own start says
// nothing: those with the volume's name and the licence, the others empty. Empty if it is another disc.
std::vector<std::uint8_t> playstation_header(const std::filesystem::path& path, std::span<const std::uint8_t> start) {
  namespace optical = devices::optical;
  constexpr std::size_t kLicenceSector = 4, kVolumeSector = 16, kSector = optical::kDataSectorBytes;
  constexpr std::string_view kSystem = "PLAYSTATION";
  const auto ext = lower(utf8(path.extension()));
  const bool chd = ext == ".chd" && optical::CdImage::is_chd(start);
  if (!chd && (ext != ".cue" || start.empty())) {
    return {};
  }
  try {
    const std::string_view sheet(reinterpret_cast<const char*>(start.data()), start.size());
    const auto open_track = [&](std::string_view track) {
      return optical::DiscFile::open(path.parent_path() / from_utf8(std::string(track)).filename());
    };
    const auto disc = chd ? optical::CdImage::from_chd_stream(optical::DiscFile::open(path))
                          : optical::CdImage::from_cue_streams(sheet, open_track);
    std::vector<std::uint8_t> header((kVolumeSector + 1) * kSector);
    const auto sector = [&](std::size_t number) {
      return std::span<std::uint8_t, kSector>(header.data() + number * kSector, kSector);
    };
    if (disc.read_data(kVolumeSector, sector(kVolumeSector)) &&
        std::string_view(reinterpret_cast<const char*>(sector(kVolumeSector).data() + 8), kSystem.size()) == kSystem) {
      disc.read_data(kLicenceSector, sector(kLicenceSector));
      return header;
    }
  } catch (const std::runtime_error&) { // a hard disk's image, or a sheet that can't be read
  }
  return {};
}

// The start of a file, as much as recognise() looks at.
std::vector<std::uint8_t> first_bytes(const std::filesystem::path& path, std::uintmax_t size) {
  std::vector<std::uint8_t> start(static_cast<std::size_t>(std::min<std::uintmax_t>(size, kRecogniseBytes)));
  std::ifstream in(path, std::ios::binary);
  in.read(reinterpret_cast<char*>(start.data()), static_cast<std::streamsize>(start.size()));
  start.resize(static_cast<std::size_t>(std::max<std::streamsize>(in.gcount(), 0)));
  if (auto header = playstation_header(path, start); !header.empty()) {
    return header;
  }
  return start;
}

} // namespace

std::optional<FirstMedium> first_medium(const std::filesystem::path& path) {
  const auto name = utf8(path.filename());
  const auto bytes_of = [](std::span<const std::byte> data) {
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(data.data());
    return std::vector<std::uint8_t>(bytes, bytes + data.size());
  };
  if (!is_archive(path)) {
    return may_be_game(name) ? std::optional(FirstMedium{name, bytes_of(read_file(path))}) : std::nullopt;
  }
  ArchiveReader zip(read_file(path), name);
  if (!std::ranges::any_of(zip.names(), may_be_game)) {
    zip.open_inner();
  }
  auto names = zip.names();
  std::erase_if(names, is_macintosh_extra);
  for (const auto& entry : names) {
    if (!may_be_game(entry)) {
      continue;
    }
    if (const auto data = zip.read(entry)) {
      return FirstMedium{entry.substr(entry.find_last_of('/') + 1), bytes_of(std::as_bytes(std::span(*data)))};
    }
  }
  return std::nullopt;
}

std::optional<Recognised> recognise_file(const std::filesystem::path& path, bool chosen) {
  const auto size = std::filesystem::file_size(path);
  const auto name = utf8(path.filename());
  if (may_be_game(name) || (chosen && !is_archive(path))) { // an .lha may be a game as it is: an Amiga's WHDLoad pack
    if (auto found = recognise(path, name, first_bytes(path, size), size); found.known()) {
      return found;
    }
  }
  if (is_archive(path)) {
    if (size > kLargestZip) {
      auto set = recognise_set(zip_file_names(path)); // a Neo Geo's largest cartridges
      return set.known() ? std::optional(std::move(set)) : std::nullopt;
    }
    ArchiveReader zip(read_file(path), name);
    if (!std::ranges::any_of(zip.names(), may_be_game)) {
      zip.open_inner();
    }
    auto names = zip.names();
    std::erase_if(names, is_macintosh_extra);
    if (auto set = recognise_set(names); set.known()) {
      return set;
    }
    for (const auto& entry : names) {
      if (!may_be_game(entry)) {
        continue;
      }
      const auto data = zip.read(entry);
      if (!data) {
        continue;
      }
      const auto* bytes = reinterpret_cast<const std::uint8_t*>(data->data());
      auto found = recognise(path, entry, {bytes, std::min(data->size(), kRecogniseBytes)}, data->size());
      if (found.known()) {
        return found;
      }
    }
  }
  return std::nullopt;
}

std::string preset_of_file(const std::filesystem::path& path, std::string_view core) {
  const auto size = std::filesystem::file_size(path);
  const auto name = utf8(path.filename());
  if (!is_archive(path)) {
    return preset_of(core, path, name, first_bytes(path, size), size);
  }
  if (size > kLargestZip) {
    return {};
  }
  const ArchiveReader zip(read_file(path), name);
  for (const auto& entry : zip.names()) {
    if (!may_be_game(entry) || is_macintosh_extra(entry)) {
      continue;
    }
    const auto data = zip.read(entry);
    if (!data) {
      continue;
    }
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(data->data());
    auto preset = preset_of(core, path, entry, {bytes, std::min(data->size(), kRecogniseBytes)}, data->size());
    if (!preset.empty()) {
      return preset;
    }
  }
  return {};
}

std::string ShelfGame::key() const { return files.empty() ? std::string{} : utf8(files.front()); }

GameShelf::GameShelf(std::filesystem::path file) : file_(std::move(file)) {
  try {
    if (!std::filesystem::exists(file_)) {
      return;
    }
    const auto root = nlohmann::json::parse(to_string(read_file(file_)));
    if (root.value("version", 0) != kShelfVersion) {
      return;
    }
    for (const auto& g : root.at("games")) {
      ShelfGame game{
          g.at("title"),         g.value("year", ""), g.value("publisher", ""), g.value("version", ""), {}, {},
          g.value("sure", false)};
      for (const auto& f : g.at("files")) {
        game.files.push_back(from_utf8(f));
      }
      for (const auto& m : g.at("machines")) {
        game.machines.push_back({m.at(0), m.at(1)});
      }
      games_.push_back(std::move(game));
    }
    for (const auto& [key, c] : root.at("choices").items()) {
      choices_.push_back({key, {c.at("core"), c.at("sync")}});
    }
  } catch (const std::exception&) {
    games_.clear(); // scanned again
  }
}

std::vector<ShelfGame> GameShelf::scan(std::span<const std::filesystem::path> folders, Progress* progress) {
  // A game's files share a folder, a name and a machine.
  using Key = std::tuple<std::filesystem::path, std::string, std::string, std::string, std::string, std::string>;
  std::map<Key, std::size_t> sets;
  std::vector<ShelfGame> games;
  for (const auto& folder : folders) {
    std::error_code ec;
    std::filesystem::recursive_directory_iterator it(folder, std::filesystem::directory_options::skip_permission_denied,
                                                     ec);
    for (; !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
      if (progress != nullptr) {
        if (progress->cancel) {
          return games;
        }
        ++progress->files;
      }
      try {
        if (!it->is_regular_file()) {
          continue;
        }
        const auto& path = it->path();
        auto found = recognise_file(path);
        if (!found) {
          continue;
        }
        const auto name = game_name(utf8(path.filename()));
        if (!name.part.empty()) {
          const auto [at, fresh] = sets.try_emplace(Key{path.parent_path(), name.title, name.year, name.publisher,
                                                        name.version, found->machines.front().core},
                                                    games.size());
          if (!fresh) {
            games[at->second].files.push_back(path);
            continue;
          }
        }
        games.push_back(
            {name.title, name.year, name.publisher, name.version, {path}, std::move(found->machines), found->sure});
      } catch (const std::exception&) {
        // a file that can't be read, or a damaged zip
      }
    }
  }
  for (auto& game : games) {
    std::ranges::sort(game.files, [](const auto& a, const auto& b) { return natural_less(utf8(a), utf8(b)); });
  }
  std::ranges::sort(games, [](const auto& a, const auto& b) {
    if (a.title != b.title) {
      return natural_less(a.title, b.title);
    }
    return natural_less(a.key(), b.key());
  });
  return games;
}

void GameShelf::set_games(std::vector<ShelfGame> games) {
  games_ = std::move(games);
  save();
}

std::vector<std::size_t> GameShelf::find(std::string_view search) const { return find(search, {}); }

std::vector<std::size_t> GameShelf::find(std::string_view search, std::span<const RecentMedia::Entry> recent) const {
  std::vector<std::string> words;
  std::string word;
  for (const char c : lower(std::string(search)) + " ") {
    if (c != ' ') {
      word += c;
    } else if (!word.empty()) {
      words.push_back(std::exchange(word, {}));
    }
  }
  std::vector<std::size_t> found, inside;
  for (std::size_t i = 0; i < games_.size(); ++i) {
    const auto& g = games_[i];
    const auto title = lower(g.title);
    const auto all = title + ' ' + lower(g.publisher) + ' ' + g.year + ' ' +
                     (g.machines.empty() ? std::string{} : g.machines.front().core);
    if (std::ranges::all_of(words, [&](const auto& w) { return all.find(w) != std::string::npos; })) {
      (words.empty() || title.starts_with(words.front()) ? found : inside).push_back(i);
    }
  }
  found.insert(found.end(), inside.begin(), inside.end());
  if (!recent.empty()) {
    std::map<std::string, std::size_t> ranks;
    for (std::size_t rank = 0; rank < recent.size(); ++rank) {
      for (const auto& path : recent[rank]) {
        ranks.try_emplace(recent_key(path), rank);
      }
    }
    std::vector<std::pair<std::size_t, std::size_t>> ranked;
    ranked.reserve(found.size());
    for (const auto game : found) {
      std::size_t rank = recent.size();
      for (const auto& path : games_[game].files) {
        if (const auto at = ranks.find(recent_key(path)); at != ranks.end()) {
          rank = std::min(rank, at->second);
        }
      }
      ranked.push_back({game, rank});
    }
    std::stable_sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
    found.clear();
    for (const auto& ranked_game : ranked) {
      found.push_back(ranked_game.first);
    }
  }
  return found;
}

std::optional<ShelfChoice> GameShelf::choice(const ShelfGame& game) const {
  const auto it = std::ranges::find(choices_, game.key(), &std::pair<std::string, ShelfChoice>::first);
  return it == choices_.end() ? std::nullopt : std::optional(it->second);
}

void GameShelf::remember(const ShelfGame& game, ShelfChoice choice) {
  const auto it = std::ranges::find(choices_, game.key(), &std::pair<std::string, ShelfChoice>::first);
  if (it != choices_.end()) {
    it->second = std::move(choice);
  } else {
    choices_.push_back({game.key(), std::move(choice)});
  }
  save();
}

void GameShelf::forget(const ShelfGame& game) {
  std::erase_if(choices_, [key = game.key()](const auto& c) { return c.first == key; });
  save();
}

void GameShelf::save() const {
  auto games = nlohmann::json::array();
  for (const auto& g : games_) {
    auto files = nlohmann::json::array();
    for (const auto& f : g.files) {
      files.push_back(utf8(f));
    }
    auto machines = nlohmann::json::array();
    for (const auto& m : g.machines) {
      machines.push_back({m.core, m.preset});
    }
    games.push_back({{"title", g.title},
                     {"year", g.year},
                     {"publisher", g.publisher},
                     {"version", g.version},
                     {"files", std::move(files)},
                     {"machines", std::move(machines)},
                     {"sure", g.sure}});
  }
  auto choices = nlohmann::json::object();
  for (const auto& [key, c] : choices_) {
    choices[key] = {{"core", c.core}, {"sync", c.sync_settings}};
  }
  const nlohmann::json root{{"version", kShelfVersion}, {"games", std::move(games)}, {"choices", std::move(choices)}};
  if (file_.has_parent_path()) {
    std::filesystem::create_directories(file_.parent_path());
  }
  const auto text = root.dump(1, ' ', false, nlohmann::json::error_handler_t::replace);
  replace_file(file_, as_bytes(text));
}

} // namespace vitrine::host

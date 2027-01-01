// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/screen_artwork/artwork_files.h"

#include "devices/video/screen_artwork/mame_layout.h"
#include "devices/video/screen_artwork/screen_artwork.h"

#include <miniz.h>

#include <algorithm>
#include <cstddef>
#include <fstream>
#include <iterator>
#include <memory>
#include <system_error>
#include <tuple>
#include <utility>

namespace vitrine::host {
namespace {

constexpr std::uintmax_t kLargest = std::uintmax_t{256} << 20;

[[nodiscard]] std::string utf8(const std::filesystem::path& path) {
  const auto text = path.u8string();
  return {text.begin(), text.end()};
}

[[nodiscard]] std::optional<std::vector<std::uint8_t>> read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    return std::nullopt;
  }
  return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in), {});
}

// Letters and digits only, in lower case; what isn't ASCII stays as it is.
[[nodiscard]] std::string plain(std::string_view text) {
  std::string result;
  for (const char c : text) {
    if (c >= 'A' && c <= 'Z') {
      result.push_back(static_cast<char>(c + 32));
    } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || static_cast<unsigned char>(c) >= 0x80) {
      result.push_back(c);
    } else if (c == '&') {
      result += "and"; // "Mickey & Donald", "Mickey and Donald"
    }
  }
  return result;
}

// A name without what stands in brackets, and what does.
struct Parts {
  std::string outside;
  std::vector<std::string> inside;
};
[[nodiscard]] Parts take_apart(std::string_view text) {
  Parts parts;
  int depth = 0;
  for (const char c : text) {
    if (c == '(' || c == '[') {
      if (depth++ == 0) {
        parts.inside.emplace_back();
      }
    } else if (c == ')' || c == ']') {
      depth = std::max(0, depth - 1);
    } else if (depth > 0) {
      parts.inside.back().push_back(c);
    } else {
      parts.outside.push_back(c);
    }
  }
  return parts;
}

// What people put before a game's name.
[[nodiscard]] std::string without_series(std::string name) {
  constexpr std::string_view kSeries[] = {"nintendo", "gameandwatch", "gamewatch", "gnw",      "microvssystem",
                                          "konami",   "tiger",        "lcd",       "handheld", "vectrex"};
  for (bool again = true; again;) {
    again = false;
    for (const std::string_view series : kSeries) {
      if (name.starts_with(series) && name.size() > series.size()) {
        name.erase(0, series.size());
        again = true;
      }
    }
  }
  return name;
}

enum class Likeness : std::uint8_t { None, Title, Exact };

// Whether a file's name is a game's. "Fire (Silver)" is one game's whole name; "Fire (Nintendo)" is every "Fire".
[[nodiscard]] Likeness likeness(std::string_view stem, const emu::ArtworkItem& game) {
  const Parts file = take_apart(stem);
  const Parts title = take_apart(game.title);
  const std::string whole = without_series(plain(stem));
  const std::string outside = without_series(plain(file.outside));
  if (whole == without_series(plain(game.title)) && !title.inside.empty()) {
    return Likeness::Exact;
  }
  const bool numbered = std::ranges::any_of(game.names, [&](const std::string& name) {
    const std::string wanted = plain(name);
    return whole == wanted || outside == wanted ||
           std::ranges::any_of(file.inside, [&](const std::string& part) { return plain(part) == wanted; });
  });
  if (numbered) {
    return Likeness::Exact;
  }
  return !outside.empty() && outside == without_series(plain(title.outside)) ? Likeness::Title : Likeness::None;
}

// The layout files of a zip archive, one after the other. An archive may have a hundred megabytes of photographs in it:
// only its directory and the layouts are read.
[[nodiscard]] std::string layouts_in(const std::filesystem::path& path) {
  constexpr mz_uint64 kLongest = 1 << 20;
  std::string result;
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  if (!in) {
    return result;
  }
  const auto size = static_cast<mz_uint64>(in.tellg());
  mz_zip_archive archive{};
  archive.m_pIO_opaque = &in;
  archive.m_pRead = [](void* file, mz_uint64 offset, void* to, std::size_t count) -> std::size_t {
    auto& stream = *static_cast<std::ifstream*>(file);
    stream.clear();
    stream.seekg(static_cast<std::streamoff>(offset));
    stream.read(static_cast<char*>(to), static_cast<std::streamsize>(count));
    return static_cast<std::size_t>(stream.gcount());
  };
  if (!mz_zip_reader_init(&archive, size, 0)) {
    return result; // it isn't a zip archive, or a broken one
  }
  const std::unique_ptr<mz_zip_archive, decltype(&mz_zip_reader_end)> close(&archive, &mz_zip_reader_end);
  for (mz_uint index = 0; index < mz_zip_reader_get_num_files(&archive); ++index) {
    mz_zip_archive_file_stat stat{};
    if (!mz_zip_reader_file_stat(&archive, index, &stat) || stat.m_uncomp_size > kLongest ||
        !plain(stat.m_filename).ends_with("lay")) {
      continue;
    }
    std::string text(static_cast<std::size_t>(stat.m_uncomp_size), '\0');
    if (mz_zip_reader_extract_to_mem(&archive, index, text.data(), text.size(), 0)) {
      result += "<!-- " + std::string(stat.m_filename) + " -->" + text;
    }
  }
  return result;
}

} // namespace

std::string describe(const ArtworkMatch& match, std::string_view wanted) {
  using How = ArtworkMatch::How;
  const std::string file = utf8(match.path.filename());
  switch (match.how) {
  case How::Chosen:
    return file + ", chosen by you";
  case How::MameName:
    return file + ", by MAME's name";
  case How::OtherName:
    return file + ", by the game's name";
  case How::Layout:
    return file + ", by its layout";
  case How::Set:
    return file + ", MAME's file for all of them";
  case How::ChosenMissing:
    return "the file you chose is gone: " + file;
  case How::Ambiguous: {
    std::string games;
    for (const std::string& rival : match.rivals) {
      games += (games.empty() ? "" : " or ") + rival;
    }
    return file + " may be for " + games + ": choose it for the right one";
  }
  case How::None:
    break;
  }
  return "none (" + std::string(wanted) + ")";
}

std::string artwork_fault(const std::filesystem::path& path) {
  const auto bytes = read_file(path);
  if (!bytes) {
    return "it can't be read";
  }
  try {
    const devices::ScreenArtwork artwork(*bytes);
    return {};
  } catch (const std::exception& e) {
    return e.what();
  }
}

void ArtworkFiles::choose(const std::string& id, std::filesystem::path file) {
  if (file.empty()) {
    choices_.erase(id);
  } else {
    choices_[id] = std::move(file);
  }
}

std::vector<ArtworkFiles::File> ArtworkFiles::list() const {
  std::vector<File> files;
  std::error_code error;
  if (folder_.empty()) {
    return files;
  }
  for (auto it = std::filesystem::recursive_directory_iterator(folder_, error);
       !error && it != std::filesystem::recursive_directory_iterator(); it.increment(error)) {
    std::error_code file_error;
    const std::string extension = plain(utf8(it->path().extension()));
    if ((extension == "zip" || extension == "png") && it->is_regular_file(file_error) &&
        it->file_size(file_error) <= kLargest && !file_error) {
      files.push_back({it->path(), utf8(it->path().stem()), extension == "zip"});
    }
  }
  // The same choice on every PC: what lies nearest the top, a zip archive before a picture, then by name
  std::ranges::sort(files, {}, [](const File& file) {
    return std::tuple(std::distance(file.path.begin(), file.path.end()), !file.zip, file.path.generic_u8string());
  });
  return files;
}

std::vector<ArtworkMatch> ArtworkFiles::find(std::span<const emu::ArtworkItem> games) const {
  using How = ArtworkMatch::How;
  const std::vector<File> files = list();
  std::vector<ArtworkMatch> matches(games.size());
  std::vector<const File*> unnamed; // files whose names say nothing
  for (const File& file : files) {
    const std::string name = plain(file.stem);
    bool known = false;
    std::vector<std::size_t> alike;
    for (std::size_t at = 0; at < games.size(); ++at) {
      if (name == plain(games[at].id)) {
        known = true;
        if (matches[at].how != How::MameName) {
          matches[at] = {How::MameName, file.path, {}};
        }
      } else if (name == plain(games[at].set)) {
        known = true;
      }
    }
    if (known) {
      continue;
    }
    Likeness best = Likeness::None;
    for (std::size_t at = 0; at < games.size(); ++at) {
      const Likeness how = likeness(file.stem, games[at]);
      if (how > best) {
        best = how;
        alike.clear();
      }
      if (how == best && how != Likeness::None) {
        alike.push_back(at);
      }
    }
    if (alike.empty()) {
      unnamed.push_back(&file);
    } else if (alike.size() == 1) {
      if (ArtworkMatch& match = matches[alike.front()]; match.how == How::None || match.how == How::Ambiguous) {
        match = {How::OtherName, file.path, {}};
      }
    } else {
      std::vector<std::string> rivals;
      for (const std::size_t at : alike) {
        rivals.push_back(games[at].title);
      }
      for (const std::size_t at : alike) {
        if (matches[at].how == How::None) {
          matches[at] = {How::Ambiguous, file.path, rivals};
        }
      }
    }
  }
  const auto missing = [&] {
    return std::ranges::any_of(matches, [](const ArtworkMatch& match) { return match.how == How::None; });
  };
  for (const File* file : unnamed) {
    if (!file->zip || !missing()) {
      continue;
    }
    const std::string layouts = layouts_in(file->path);
    for (std::size_t at = 0; at < games.size(); ++at) {
      if (matches[at].how == How::None && games[at].set.empty() && devices::layout_mentions(layouts, games[at].id)) {
        matches[at] = {How::Layout, file->path, {}};
      }
    }
  }
  for (std::size_t at = 0; at < games.size(); ++at) {
    if (matches[at].how == How::None && !games[at].set.empty()) {
      const auto set = std::ranges::find_if(
          files, [&](const File& file) { return file.zip && plain(file.stem) == plain(games[at].set); });
      if (set != files.end()) {
        matches[at] = {How::Set, set->path, {}};
      }
    }
    if (const auto chosen = choices_.find(games[at].id); chosen != choices_.end()) {
      std::error_code error;
      if (std::filesystem::is_regular_file(chosen->second, error)) {
        matches[at] = {How::Chosen, chosen->second, {}};
      } else if (!matches[at].found()) {
        matches[at] = {How::ChosenMissing, chosen->second, {}};
      }
    }
  }
  return matches;
}

std::optional<std::vector<std::uint8_t>> ArtworkFiles::load(std::span<const emu::ArtworkItem> games,
                                                            std::string_view wanted) const {
  if (wanted.starts_with('?')) {
    const std::string name = plain(utf8(std::filesystem::path(wanted.substr(1)).stem()));
    for (const File& file : name.empty() ? std::vector<File>{} : list()) {
      if (plain(file.stem) == name) {
        return read_file(file.path);
      }
    }
    return std::nullopt;
  }
  const auto game = std::ranges::find(games, wanted, &emu::ArtworkItem::id);
  if (game == games.end()) {
    return std::nullopt;
  }
  const ArtworkMatch match = find(games)[static_cast<std::size_t>(game - games.begin())];
  return match.found() ? read_file(match.path) : std::nullopt;
}

} // namespace vitrine::host

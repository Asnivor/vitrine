// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <condition_variable>
#include <deque>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace vitrine::host {

// Box art and media scans for a game, found from its tape's or disk's MD5 (backlog 9). The files
// are the publishers' artwork, fetched on demand for the user's own copy and cached locally; none
// of it is shipped. Cosmetic only: nothing here touches emulation.
struct Artwork {
  struct Scan {
    std::string name;  // the file's name in the database ("Starbike_SideA.jpg")
    std::filesystem::path file;
  };
  std::string title;
  std::string publisher;
  int year = 0;
  std::filesystem::path inlay;  // the front inlay (box art); empty if there is none
  std::vector<Scan> media_scans;  // the cassette or disk itself, side by side
};

// What ZXInfo says about an entry (parsed; for tests and the service).
struct ArtworkEntry {
  std::string title;
  std::string publisher;
  int year = 0;
  std::string inlay_path;               // site path, e.g. /zxdb/sinclair/entries/0004849/Starbike.jpg
  std::vector<std::string> scan_paths;  // media scans, in the database's order
};

// ZXInfo's /v3/filecheck/{md5} response: the entry id, or nullopt if the file is not known.
[[nodiscard]] std::optional<std::string> parse_zxinfo_filecheck(std::string_view json);
// ZXInfo's /v3/games/{id}?mode=full response.
[[nodiscard]] ArtworkEntry parse_zxinfo_entry(std::string_view json);
// Of a tape's media scans, the one for the side named in `medium_name` ("... Side B.tzx").
[[nodiscard]] std::size_t pick_media_scan(const std::vector<Artwork::Scan>& scans, std::string_view medium_name);

// Looks media up at ZXInfo (api.zxinfo.dk, ZXDB's API) and downloads their artwork from Spectrum
// Computing, on a background thread, caching everything under `cache_dir`/<md5>/: a lookup is made
// once per file, ever (a file that is not in the database is remembered as such).
class ArtworkService {
public:
  enum class Status { Pending, Found, NotFound, Failed };

  ArtworkService(std::filesystem::path cache_dir, std::string user_agent);
  ~ArtworkService();
  ArtworkService(const ArtworkService&) = delete;
  ArtworkService& operator=(const ArtworkService&) = delete;

  // Starts a lookup unless one is known or under way. Returns at once.
  void request(const std::string& md5);
  // nullopt: never requested.
  [[nodiscard]] std::optional<Status> status(const std::string& md5) const;
  [[nodiscard]] std::optional<Artwork> artwork(const std::string& md5) const;

private:
  void run();
  void lookup(const std::string& md5);
  [[nodiscard]] bool load_cached(const std::string& md5);

  std::filesystem::path cache_dir_;
  std::string user_agent_;
  mutable std::mutex mutex_;
  std::condition_variable wake_;
  std::deque<std::string> queue_;
  std::map<std::string, Status> status_;
  std::map<std::string, Artwork> artwork_;
  bool stop_ = false;
  std::thread worker_;
};

} // namespace vitrine::host

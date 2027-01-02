// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <condition_variable>
#include <deque>
#include <filesystem>
#include <map>
#include <mutex>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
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
    int width = 0;  // the picture's size, 0 if unknown
    int height = 0;
  };
  std::string title;
  std::string publisher;
  int year = 0;
  std::filesystem::path inlay;  // the front inlay (box art); empty if there is none
  std::vector<Scan> inlays;      // every front inlay of the release; `inlay` is the best of them
  std::vector<Scan> media_scans;  // the cassette or disk itself, side by side
  // The loading screen as a screen dump (the Spectrum's 6912 bytes), empty if the database has none.
  std::filesystem::path loading_screen;
  // Pictures of the game running (libretro's title screen and in-game shot), where the source has them.
  std::vector<Scan> screens;
};

// Where a medium's artwork is looked up. ZXInfo (the Spectrum) knows a file by its MD5; libretro's
// thumbnail sets (the CPC, the GX4000) by the game's name, in TOSEC's style.
struct ArtworkQuery {
  std::string md5;  // the cache's key, whatever the source
  enum class Source { ZxInfo, Libretro } source = Source::ZxInfo;
  std::string system;  // libretro's set: "Amstrad - CPC"
  std::string name;    // the medium's name: "Manic Miner (1992)(Revelation Software).dsk"
};

// Where a core's media are looked up; nullopt if nowhere. `name` is the medium's, with its extension.
[[nodiscard]] std::optional<ArtworkQuery> artwork_query(std::string_view core, std::string md5, std::string name);

// The names to try in a libretro set for a medium's name, best first: the TOSEC name with its flags
// ([a], [cr]...), side and disc numbering, and extension taken off ("Title (Year)(Publisher)"), then the
// title alone; each with libretro's substitutes for the characters a file name can't hold (as _).
[[nodiscard]] std::vector<std::string> libretro_names(std::string_view medium_name);

// What ZXInfo says about an entry (parsed; for tests and the service).
//
// The database doesn't tie its pictures to a release (a "Media scan" is just a path), but a
// re-release's files carry its publisher in their names ("RoboCop(HitSquad)_Media.jpg") and the
// original's carry none. The file's MD5 gives its archive, the archive its release, and so the
// release's own inlays and scans: the +3 disk's box rather than the cassette's, say.
struct ArtworkEntry {
  std::string title;
  std::string publisher;
  int year = 0;
  int release = 0;                       // the release the MD5 belongs to (0: the original)
  std::vector<std::string> inlay_paths;  // site paths, e.g. /zxdb/sinclair/entries/0004849/Starbike.jpg
  std::vector<std::string> scan_paths;   // media scans, in the database's order
  std::string loading_screen_path;       // the "Loading screen" screen dump (.scr), if any
};

// ZXInfo's /v3/filecheck/{md5} response: the entry id, or nullopt if the file is not known.
[[nodiscard]] std::optional<std::string> parse_zxinfo_filecheck(std::string_view json);
// ZXInfo's /v3/games/{id}?mode=full response; `md5` (the file's) picks the release's pictures.
[[nodiscard]] ArtworkEntry parse_zxinfo_entry(std::string_view json, std::string_view md5 = {});
// Of a release's front inlays, the box art: the first that is a single panel (no wider than 1.3:1),
// as an unfolded cassette inlay is too small to read; else the first.
[[nodiscard]] std::optional<std::size_t> pick_inlay(const std::vector<Artwork::Scan>& inlays);
// What a media scan shows. The database doesn't say, and one entry mixes its tape and disk releases'
// scans, but the shape does: a cassette is landscape (about 1.55:1), a 3" disk portrait (about 0.8:1),
// a 3.5" or 5.25" disk about square.
enum class MediaShape { Cassette, Disk };
[[nodiscard]] std::optional<MediaShape> scan_shape(const Artwork::Scan& scan);
// Of the media scans of that shape (or of unknown shape), the one for the side named in `medium_name`
// ("... Side B.tzx"), else the first; nullopt if there is none of that shape.
[[nodiscard]] std::optional<std::size_t> pick_media_scan(const std::vector<Artwork::Scan>& scans,
                                                         std::string_view medium_name, MediaShape shape);
// A JPEG's or PNG's width and height from its header; nullopt for anything else.
[[nodiscard]] std::optional<std::pair<int, int>> image_size(std::span<const std::uint8_t> bytes);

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

  // Starts a lookup unless one is known or under way. Returns at once. (By MD5 alone: ZXInfo.)
  void request(const std::string& md5);
  void request(const ArtworkQuery& query);
  // nullopt: never requested.
  [[nodiscard]] std::optional<Status> status(const std::string& md5) const;
  [[nodiscard]] std::optional<Artwork> artwork(const std::string& md5) const;

private:
  void run();
  void lookup(const ArtworkQuery& query);
  void lookup_libretro(const ArtworkQuery& query);
  [[nodiscard]] bool load_cached(const std::string& md5);

  std::filesystem::path cache_dir_;
  std::string user_agent_;
  mutable std::mutex mutex_;
  std::condition_variable wake_;
  std::deque<ArtworkQuery> queue_;
  std::map<std::string, Status> status_;
  std::map<std::string, Artwork> artwork_;
  bool stop_ = false;
  std::thread worker_;
};

} // namespace vitrine::host

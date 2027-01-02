// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/artwork/artwork_service.h"

#include <curl/curl.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <string_view>
#include <utility>

namespace vitrine::host {

namespace {

using json = nlohmann::json;

constexpr const char* kApi = "https://api.zxinfo.dk/v3";
constexpr const char* kFiles = "https://spectrumcomputing.co.uk";
constexpr const char* kLibretro = "https://thumbnails.libretro.com";
constexpr long kTimeoutSeconds = 20;
constexpr std::size_t kMaxDownload = 16u << 20;  // no inlay is anywhere near this
// artwork.json: 3 adds the loading screen; 2 picks the release's own inlays and scans (1 took the
// entry's first inlay)
constexpr int kCacheVersion = 3;

std::string lower(std::string_view s) {
  std::string out(s);
  std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

bool is_picture(std::string_view path) {
  const auto p = lower(path);
  return p.ends_with(".jpg") || p.ends_with(".jpeg") || p.ends_with(".png") || p.ends_with(".gif");
}

struct Response {
  long code = 0;
  std::string body;
};

std::size_t append(char* data, std::size_t size, std::size_t count, void* user) {
  auto* body = static_cast<std::string*>(user);
  if (body->size() + size * count > kMaxDownload) {
    return 0;  // too big: abort
  }
  body->append(data, size * count);
  return size * count;
}

// A GET; code 0 if it could not be made at all.
Response get(const std::string& url, const std::string& user_agent) {
  Response r;
  CURL* curl = curl_easy_init();
  if (curl == nullptr) {
    return r;
  }
  curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl, CURLOPT_USERAGENT, user_agent.c_str());
  curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
  curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT, kTimeoutSeconds);
  curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, append);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &r.body);
  if (curl_easy_perform(curl) == CURLE_OK) {
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &r.code);
  }
  curl_easy_cleanup(curl);
  return r;
}

bool write_file(const std::filesystem::path& path, std::string_view data) {
  std::ofstream out(path, std::ios::binary);
  out.write(data.data(), static_cast<std::streamsize>(data.size()));
  return static_cast<bool>(out);
}

} // namespace

std::optional<std::string> parse_zxinfo_filecheck(std::string_view text) {
  const auto j = json::parse(text, nullptr, false);
  if (j.is_discarded() || !j.is_object() || !j.contains("entry_id") || !j["entry_id"].is_string()) {
    return std::nullopt;
  }
  return j["entry_id"].get<std::string>();
}

namespace {

std::string file_name(std::string_view path) {
  const auto slash = path.find_last_of('/');
  return std::string(slash == std::string_view::npos ? path : path.substr(slash + 1));
}

// letters and digits only, lower case: "The Hit Squad" and "HitSquad" compare as "thehitsquad", "hitsquad"
std::string squash(std::string_view s) {
  std::string out;
  for (const unsigned char c : s) {
    if (std::isalnum(c) != 0) {
      out.push_back(static_cast<char>(std::tolower(c)));
    }
  }
  return out;
}

// The publisher a picture's name gives: "RoboCop(HitSquad)_Media.jpg" -> "hitsquad"; none -> "".
std::string publisher_tag(std::string_view path) {
  const auto name = file_name(path);
  const auto open = name.find('(');
  const auto close = name.find(')', open == std::string::npos ? 0 : open);
  return open == std::string::npos || close == std::string::npos ? "" : squash(name.substr(open + 1, close - open - 1));
}

} // namespace

ArtworkEntry parse_zxinfo_entry(std::string_view text, std::string_view md5) {
  ArtworkEntry e;
  const auto j = json::parse(text, nullptr, false);
  if (j.is_discarded() || !j.is_object()) {
    return e;
  }
  const json& s = j.contains("_source") ? j["_source"] : j;
  e.title = s.value("title", "");
  e.year = s.value("originalYearOfRelease", 0);
  if (s.contains("publishers") && s["publishers"].is_array() && !s["publishers"].empty()) {
    e.publisher = s["publishers"][0].value("name", "");
  }

  // the release: md5 -> its archive (or file) -> the release with that file -> its publisher
  std::string release_publisher;
  if (!md5.empty() && s.contains("md5hash") && s["md5hash"].is_array()) {
    for (const auto& h : s["md5hash"]) {
      if (h.value("md5", "") != md5) {
        continue;
      }
      const auto archive = h.value("archive", h.value("filename", ""));
      for (const auto& r : s.value("releases", json::array())) {
        for (const auto& f : r.value("files", json::array())) {
          if (!archive.empty() && file_name(f.value("path", "")) == archive) {
            e.release = r.value("releaseSeq", 0);
            const auto pubs = r.value("publishers", json::array());
            if (!pubs.empty()) {
              release_publisher = squash(pubs[0].value("name", ""));
            }
          }
        }
      }
    }
  }
  // a picture is the release's if its name's publisher is the release's (none for the original)
  const auto ours = [&](const std::string& path) {
    const auto tag = publisher_tag(path);
    if (e.release == 0) {
      return tag.empty() || (!release_publisher.empty() && release_publisher.find(tag) != std::string::npos);
    }
    return !tag.empty() && !release_publisher.empty() &&
           (release_publisher.find(tag) != std::string::npos || tag.find(release_publisher) != std::string::npos);
  };

  std::vector<std::string> fronts, inlays, scans, loading;
  if (s.contains("additionalDownloads") && s["additionalDownloads"].is_array()) {
    for (const auto& d : s["additionalDownloads"]) {
      const std::string type = d.value("type", "");
      const std::string path = d.value("path", "");
      if (type == "Loading screen" && lower(path).ends_with(".scr")) {
        loading.push_back(path);
        continue;
      }
      if (path.empty() || !is_picture(path)) {
        continue;
      }
      if (type == "Inlay - Front") {
        fronts.push_back(path);
      } else if (type.starts_with("Inlay")) {
        inlays.push_back(path);
      } else if (type == "Media scan") {
        scans.push_back(path);
      }
    }
  }
  // the release's own, or every one if none is clearly the release's
  const auto choose = [&](const std::vector<std::string>& all) {
    std::vector<std::string> mine;
    std::ranges::copy_if(all, std::back_inserter(mine), ours);
    return mine.empty() ? all : mine;
  };
  e.inlay_paths = choose(fronts.empty() ? inlays : fronts);  // no front alone: a whole inlay will do
  e.scan_paths = choose(scans);
  if (const auto mine = choose(loading); !mine.empty()) {
    e.loading_screen_path = mine.front();
  }
  return e;
}

std::optional<std::size_t> pick_inlay(const std::vector<Artwork::Scan>& inlays) {
  if (inlays.empty()) {
    return std::nullopt;
  }
  for (std::size_t i = 0; i < inlays.size(); ++i) {
    if (inlays[i].width > 0 && inlays[i].height > 0 && inlays[i].width * 10 <= inlays[i].height * 13) {
      return i;
    }
  }
  return 0;
}

std::optional<MediaShape> scan_shape(const Artwork::Scan& scan) {
  if (scan.width <= 0 || scan.height <= 0) {
    return std::nullopt;
  }
  return scan.width * 4 > scan.height * 5 ? MediaShape::Cassette : MediaShape::Disk;  // wider than 1.25:1
}

std::optional<std::size_t> pick_media_scan(const std::vector<Artwork::Scan>& scans, std::string_view medium_name,
                                           MediaShape shape) {
  std::vector<std::size_t> fit;
  for (std::size_t i = 0; i < scans.size(); ++i) {
    if (scan_shape(scans[i]).value_or(shape) == shape) {
      fit.push_back(i);
    }
  }
  if (fit.empty()) {
    return std::nullopt;
  }
  const auto name = lower(medium_name);
  // the side the medium's name gives, as letter or number
  for (const auto& [words, marks] : std::vector<std::pair<std::vector<std::string>, std::vector<std::string>>>{
           {{"side b", "side 2", "sideb"}, {"sideb", "side_b", "side b", "side2", "side_2", "_b."}},
           {{"side a", "side 1", "sidea"}, {"sidea", "side_a", "side a", "side1", "side_1", "_a."}}}) {
    if (std::ranges::none_of(words, [&](const std::string& w) { return name.find(w) != std::string::npos; })) {
      continue;
    }
    for (const auto i : fit) {
      const auto scan = lower(scans[i].name);
      if (std::ranges::any_of(marks, [&](const std::string& m) { return scan.find(m) != std::string::npos; })) {
        return i;
      }
    }
  }
  return fit.front();
}

std::optional<std::pair<int, int>> image_size(std::span<const std::uint8_t> d) {
  const auto be16 = [&](std::size_t at) { return (d[at] << 8) | d[at + 1]; };
  if (d.size() >= 24 && d[0] == 0x89 && d[1] == 'P' && d[2] == 'N' && d[3] == 'G') {  // IHDR comes first
    const auto be32 = [&](std::size_t at) { return (be16(at) << 16) | be16(at + 2); };
    return std::pair{be32(16), be32(20)};
  }
  if (d.size() < 4 || d[0] != 0xFF || d[1] != 0xD8) {
    return std::nullopt;
  }
  // JPEG: walk the markers to a start-of-frame (SOF0-SOF15, but not DHT C4, JPG C8 or DAC CC)
  for (std::size_t at = 2; at + 9 < d.size();) {
    if (d[at] != 0xFF) {
      return std::nullopt;
    }
    const int marker = d[at + 1];
    if (marker == 0xFF) {  // fill byte
      ++at;
      continue;
    }
    if (marker == 0xD8 || marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) {  // no length
      at += 2;
      continue;
    }
    if (marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC) {
      return std::pair{be16(at + 7), be16(at + 5)};
    }
    at += 2 + static_cast<std::size_t>(be16(at + 2));
  }
  return std::nullopt;
}

ArtworkService::ArtworkService(std::filesystem::path cache_dir, std::string user_agent)
    : cache_dir_(std::move(cache_dir)), user_agent_(std::move(user_agent)) {
  curl_global_init(CURL_GLOBAL_DEFAULT);
  worker_ = std::thread([this] { run(); });
}

ArtworkService::~ArtworkService() {
  {
    const std::lock_guard lock(mutex_);
    stop_ = true;
  }
  wake_.notify_all();
  worker_.join();
  curl_global_cleanup();
}

void ArtworkService::request(const std::string& md5) { request(ArtworkQuery{md5}); }

void ArtworkService::request(const ArtworkQuery& query) {
  {
    const std::lock_guard lock(mutex_);
    if (query.md5.empty() || status_.contains(query.md5)) {
      return;
    }
    status_[query.md5] = Status::Pending;
    queue_.push_back(query);
  }
  wake_.notify_one();
}

std::optional<ArtworkService::Status> ArtworkService::status(const std::string& md5) const {
  const std::lock_guard lock(mutex_);
  const auto it = status_.find(md5);
  return it == status_.end() ? std::nullopt : std::optional<Status>(it->second);
}

std::optional<Artwork> ArtworkService::artwork(const std::string& md5) const {
  const std::lock_guard lock(mutex_);
  const auto it = artwork_.find(md5);
  return it == artwork_.end() ? std::nullopt : std::optional<Artwork>(it->second);
}

void ArtworkService::run() {
  for (;;) {
    ArtworkQuery query;
    {
      std::unique_lock lock(mutex_);
      wake_.wait(lock, [this] { return stop_ || !queue_.empty(); });
      if (stop_) {
        return;
      }
      query = queue_.front();
      queue_.pop_front();
    }
    if (!load_cached(query.md5)) {
      if (query.source == ArtworkQuery::Source::Libretro) {
        lookup_libretro(query);
      } else {
        lookup(query);
      }
    }
  }
}

// <cache>/<md5>/artwork.json, written once a lookup has an answer (found or not).
bool ArtworkService::load_cached(const std::string& md5) {
  const auto dir = cache_dir_ / md5;
  std::ifstream in(dir / "artwork.json", std::ios::binary);
  if (!in) {
    return false;
  }
  const std::string text((std::istreambuf_iterator<char>(in)), {});
  const auto j = json::parse(text, nullptr, false);
  if (j.is_discarded()) {
    return false;
  }
  if (j.value("found", false) && j.value("version", 1) < kCacheVersion) {
    return false;  // from before the release's own pictures were picked: look again
  }
  const std::lock_guard lock(mutex_);
  if (!j.value("found", false)) {
    status_[md5] = Status::NotFound;
    return true;
  }
  Artwork a;
  a.title = j.value("title", "");
  a.publisher = j.value("publisher", "");
  a.year = j.value("year", 0);
  const auto pictures = [&](const char* key) {
    std::vector<Artwork::Scan> out;
    for (const auto& s : j.value(key, json::array())) {
      Artwork::Scan scan{s.value("name", ""), dir / s.value("file", "")};
      std::ifstream file(scan.file, std::ios::binary);
      std::vector<std::uint8_t> head(64 * 1024);  // a JPEG's frame header is near the start
      file.read(reinterpret_cast<char*>(head.data()), static_cast<std::streamsize>(head.size()));
      head.resize(static_cast<std::size_t>(file.gcount()));
      if (const auto size = image_size(head)) {
        scan.width = size->first;
        scan.height = size->second;
      }
      out.push_back(std::move(scan));
    }
    return out;
  };
  a.inlays = pictures("inlays");
  if (const auto best = pick_inlay(a.inlays)) {
    a.inlay = a.inlays[*best].file;
  }
  a.media_scans = pictures("scans");
  a.screens = pictures("screens");
  if (const auto scr = j.value("loading_screen", std::string()); !scr.empty()) {
    a.loading_screen = dir / scr;
  }
  artwork_[md5] = std::move(a);
  status_[md5] = Status::Found;
  return true;
}

void ArtworkService::lookup(const ArtworkQuery& query) {
  const auto& md5 = query.md5;
  const auto fail = [&](Status s) {
    const std::lock_guard lock(mutex_);
    status_[md5] = s;
  };
  const auto check = get(std::string(kApi) + "/filecheck/" + md5, user_agent_);
  if (check.code == 0 || check.code >= 500) {
    fail(Status::Failed);  // offline or the service is down: try again another time
    return;
  }
  std::error_code ec;
  const auto dir = cache_dir_ / md5;
  std::filesystem::create_directories(dir, ec);
  const auto id = check.code == 200 ? parse_zxinfo_filecheck(check.body) : std::nullopt;
  if (!id) {
    write_file(dir / "artwork.json", json{{"found", false}}.dump());
    fail(Status::NotFound);
    return;
  }
  const auto entry_response = get(std::string(kApi) + "/games/" + *id + "?mode=full", user_agent_);
  if (entry_response.code != 200) {
    fail(Status::Failed);
    return;
  }
  const auto entry = parse_zxinfo_entry(entry_response.body, md5);
  json info{{"found", true},           {"version", kCacheVersion}, {"id", *id},
            {"title", entry.title},    {"publisher", entry.publisher},
            {"year", entry.year},      {"release", entry.release}};
  const auto download = [&](const std::string& path, const std::string& file) {
    const auto r = get(std::string(kFiles) + path, user_agent_);
    return r.code == 200 && !r.body.empty() && write_file(dir / file, r.body);
  };
  const auto ext = [](const std::string& path) {
    const auto dot = path.find_last_of('.');
    return dot == std::string::npos ? std::string(".jpg") : lower(path.substr(dot));
  };
  const auto fetch = [&](const std::vector<std::string>& paths, const char* stem, std::size_t most) {
    json out = json::array();
    for (std::size_t i = 0; i < paths.size() && i < most; ++i) {
      const auto file = stem + std::to_string(i + 1) + ext(paths[i]);
      if (download(paths[i], file)) {
        out.push_back({{"name", file_name(paths[i])}, {"file", file}});
      }
    }
    return out;
  };
  info["inlays"] = fetch(entry.inlay_paths, "inlay", 4);
  info["scans"] = fetch(entry.scan_paths, "scan", 8);
  if (!entry.loading_screen_path.empty() && download(entry.loading_screen_path, "loading.scr")) {
    info["loading_screen"] = "loading.scr";
  }
  write_file(dir / "artwork.json", info.dump(2));
  if (!load_cached(md5)) {
    fail(Status::Failed);
  }
}

std::optional<ArtworkQuery> artwork_query(std::string_view core, std::string md5, std::string name) {
  if (core == "zxspectrum") {
    return ArtworkQuery{std::move(md5)};
  }
  constexpr std::pair<std::string_view, std::string_view> kSets[] = {
      {"amstradcpc", "Amstrad - CPC"},      {"c64", "Commodore - 64"},     {"amiga", "Commodore - Amiga"},
      {"msx", "Microsoft - MSX"},           {"c16", "Commodore - Plus-4"}, {"vic20", "Commodore - VIC-20"},
      {"atari800", "Atari - 8-bit Family"},
  };
  const auto found = std::ranges::find(kSets, core, &std::pair<std::string_view, std::string_view>::first);
  if (found == std::end(kSets)) {
    return std::nullopt;
  }
  std::string set(found->second);
  const auto file = lower(name);
  if (core == "amstradcpc" && (file.ends_with(".cpr") || file.ends_with(".bin"))) { // a cartridge
    set = "Amstrad - GX4000";
  }
  return ArtworkQuery{std::move(md5), ArtworkQuery::Source::Libretro, std::move(set), std::move(name)};
}

std::vector<std::string> libretro_names(std::string_view medium_name) {
  // the extension (a short one with no space after the dot: a title may have dots of its own)
  const auto drop_extension = [](std::string& n) {
    while (!n.empty() && n.back() == ' ') {
      n.pop_back();
    }
    if (const auto dot = n.find_last_of('.');
        dot != std::string::npos && n.size() - dot <= 5 && n.find(' ', dot) == std::string::npos) {
      n.erase(dot);
    }
  };
  std::string name(medium_name);
  drop_extension(name);
  // TOSEC's flags in square brackets
  for (auto open = name.find('['); open != std::string::npos; open = name.find('[')) {
    const auto close = name.find(']', open);
    name.erase(open, close == std::string::npos ? std::string::npos : close - open + 1);
  }
  // the groups in round brackets: the first two (year, publisher) are the release's; any saying which
  // side or disc it is (Vitrine's own "(side A)" too) are left out
  std::string kept, all;  // the first two groups; every group but the numbering (a language, say)
  int groups = 0;
  for (std::size_t i = 0; i < name.size();) {
    if (name[i] == '(') {
      const auto close = name.find(')', i);
      const auto group = name.substr(i, close == std::string::npos ? std::string::npos : close - i + 1);
      const auto l = lower(group);
      const bool numbering = l.starts_with("(side") || l.starts_with("(disk") || l.starts_with("(disc") ||
                             l.starts_with("(part") || l.starts_with("(tape");
      if (!numbering) {
        all += group;
        if (groups < 2) {
          kept += group;
        }
        ++groups;
      }
      i = close == std::string::npos ? name.size() : close + 1;
    } else {
      kept += name[i];
      all += name[i++];
    }
  }
  const auto trim = [](std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '-' || s.back() == '_')) {
      s.pop_back();
    }
    while (!s.empty() && s.front() == ' ') {
      s.erase(s.begin());
    }
    return s;
  };
  const auto safe = [](std::string s) {
    static constexpr std::string_view kUnsafe = "&*/:`<>?\\|";
    for (auto& c : s) {
      if (kUnsafe.find(c) != std::string_view::npos) {
        c = '_';
      }
    }
    return s;
  };
  std::vector<std::string> out;
  const auto add = [&](std::string s) {
    s = safe(trim(std::move(s)));
    if (!s.empty() && std::ranges::find(out, s) == out.end()) {
      out.push_back(std::move(s));
    }
  };
  drop_extension(kept);  // ("Game.dsk (side A)": Vitrine's side follows the extension)
  drop_extension(all);
  add(kept);
  add(all);
  add(kept.substr(0, kept.find(" (")));
  add(kept.substr(0, kept.find('(')));
  return out;
}

namespace {

// A path segment for a URL: everything but the unreserved characters percent-encoded.
std::string url_segment(std::string_view s) {
  static constexpr char kHex[] = "0123456789ABCDEF";
  std::string out;
  for (const char ch : s) {
    const auto c = static_cast<unsigned char>(ch);
    if (std::isalnum(c) != 0 || c == '-' || c == '_' || c == '.' || c == '~') {
      out.push_back(ch);
    } else {
      out.push_back('%');
      out.push_back(kHex[c >> 4]);
      out.push_back(kHex[c & 15]);
    }
  }
  return out;
}

} // namespace

// libretro's thumbnails by name: the box art (Named_Boxarts), the title screen (Named_Titles) and an
// in-game shot (Named_Snaps), each a PNG under the game's name, for the first name the set has a box for.
void ArtworkService::lookup_libretro(const ArtworkQuery& query) {
  const auto& md5 = query.md5;
  const auto fail = [&](Status s) {
    const std::lock_guard lock(mutex_);
    status_[md5] = s;
  };
  std::error_code ec;
  const auto dir = cache_dir_ / md5;
  const auto url = [&](std::string_view kind, const std::string& name) {
    return std::string(kLibretro) + "/" + url_segment(query.system) + "/" + std::string(kind) + "/" +
           url_segment(name) + ".png";
  };
  for (const auto& name : libretro_names(query.name)) {
    const auto box = get(url("Named_Boxarts", name), user_agent_);
    if (box.code == 0 || box.code >= 500) {
      fail(Status::Failed);  // offline, or the server is down: try again another time
      return;
    }
    if (box.code != 200 || box.body.empty()) {
      continue;
    }
    std::filesystem::create_directories(dir, ec);
    json info{{"found", true}, {"version", kCacheVersion}, {"source", "libretro"}, {"title", name}};
    json inlays = json::array();
    if (write_file(dir / "inlay1.png", box.body)) {
      inlays.push_back({{"name", name + ".png"}, {"file", "inlay1.png"}});
    }
    info["inlays"] = inlays;
    json screens = json::array();
    for (const std::string_view kind : {std::string_view("Named_Titles"), std::string_view("Named_Snaps")}) {
      const auto r = get(url(kind, name), user_agent_);
      const std::string file = kind == "Named_Titles" ? "title.png" : "snap.png";
      if (r.code == 200 && !r.body.empty() && write_file(dir / file, r.body)) {
        screens.push_back({{"name", std::string(kind) + "/" + name + ".png"}, {"file", file}});
      }
    }
    info["screens"] = screens;
    info["scans"] = json::array();
    write_file(dir / "artwork.json", info.dump(2));
    if (!load_cached(md5)) {
      fail(Status::Failed);
    }
    return;
  }
  std::filesystem::create_directories(dir, ec);
  write_file(dir / "artwork.json", json{{"found", false}}.dump());
  fail(Status::NotFound);
}

} // namespace vitrine::host

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/artwork/artwork_service.h"

#include <curl/curl.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>

namespace vitrine::host {

namespace {

using json = nlohmann::json;

constexpr const char* kApi = "https://api.zxinfo.dk/v3";
constexpr const char* kFiles = "https://spectrumcomputing.co.uk";
constexpr long kTimeoutSeconds = 20;
constexpr std::size_t kMaxDownload = 16u << 20;  // no inlay is anywhere near this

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

ArtworkEntry parse_zxinfo_entry(std::string_view text) {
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
  if (s.contains("additionalDownloads") && s["additionalDownloads"].is_array()) {
    for (const auto& d : s["additionalDownloads"]) {
      const std::string type = d.value("type", "");
      const std::string path = d.value("path", "");
      if (path.empty() || !is_picture(path)) {
        continue;
      }
      if (type == "Inlay - Front" && e.inlay_path.empty()) {
        e.inlay_path = path;
      } else if (type == "Media scan") {
        e.scan_paths.push_back(path);
      }
    }
    if (e.inlay_path.empty()) {  // no front alone: a whole inlay will do
      for (const auto& d : s["additionalDownloads"]) {
        const std::string path = d.value("path", "");
        if (d.value("type", "").starts_with("Inlay") && is_picture(path)) {
          e.inlay_path = path;
          break;
        }
      }
    }
  }
  return e;
}

std::size_t pick_media_scan(const std::vector<Artwork::Scan>& scans, std::string_view medium_name) {
  const auto name = lower(medium_name);
  // the side the medium's name gives, as letter or number
  for (const auto& [words, marks] : std::vector<std::pair<std::vector<std::string>, std::vector<std::string>>>{
           {{"side b", "side 2", "sideb"}, {"sideb", "side_b", "side b", "side2", "side_2", "_b."}},
           {{"side a", "side 1", "sidea"}, {"sidea", "side_a", "side a", "side1", "side_1", "_a."}}}) {
    if (std::ranges::none_of(words, [&](const std::string& w) { return name.find(w) != std::string::npos; })) {
      continue;
    }
    for (std::size_t i = 0; i < scans.size(); ++i) {
      const auto scan = lower(scans[i].name);
      if (std::ranges::any_of(marks, [&](const std::string& m) { return scan.find(m) != std::string::npos; })) {
        return i;
      }
    }
  }
  return 0;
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

void ArtworkService::request(const std::string& md5) {
  {
    const std::lock_guard lock(mutex_);
    if (md5.empty() || status_.contains(md5)) {
      return;
    }
    status_[md5] = Status::Pending;
    queue_.push_back(md5);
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
    std::string md5;
    {
      std::unique_lock lock(mutex_);
      wake_.wait(lock, [this] { return stop_ || !queue_.empty(); });
      if (stop_) {
        return;
      }
      md5 = queue_.front();
      queue_.pop_front();
    }
    if (!load_cached(md5)) {
      lookup(md5);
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
  const std::lock_guard lock(mutex_);
  if (!j.value("found", false)) {
    status_[md5] = Status::NotFound;
    return true;
  }
  Artwork a;
  a.title = j.value("title", "");
  a.publisher = j.value("publisher", "");
  a.year = j.value("year", 0);
  if (const auto inlay = j.value("inlay", ""); !inlay.empty()) {
    a.inlay = dir / inlay;
  }
  for (const auto& s : j.value("scans", json::array())) {
    a.media_scans.push_back({s.value("name", ""), dir / s.value("file", "")});
  }
  artwork_[md5] = std::move(a);
  status_[md5] = Status::Found;
  return true;
}

void ArtworkService::lookup(const std::string& md5) {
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
  const auto entry = parse_zxinfo_entry(entry_response.body);
  json info{{"found", true}, {"id", *id}, {"title", entry.title}, {"publisher", entry.publisher}, {"year", entry.year}};
  const auto download = [&](const std::string& path, const std::string& file) {
    const auto r = get(std::string(kFiles) + path, user_agent_);
    return r.code == 200 && !r.body.empty() && write_file(dir / file, r.body);
  };
  const auto ext = [](const std::string& path) {
    const auto dot = path.find_last_of('.');
    return dot == std::string::npos ? std::string(".jpg") : lower(path.substr(dot));
  };
  if (!entry.inlay_path.empty() && download(entry.inlay_path, "inlay" + ext(entry.inlay_path))) {
    info["inlay"] = "inlay" + ext(entry.inlay_path);
  }
  json scans = json::array();
  for (std::size_t i = 0; i < entry.scan_paths.size(); ++i) {
    const auto& path = entry.scan_paths[i];
    const auto file = "scan" + std::to_string(i + 1) + ext(path);
    if (download(path, file)) {
      const auto slash = path.find_last_of('/');
      scans.push_back({{"name", path.substr(slash == std::string::npos ? 0 : slash + 1)}, {"file", file}});
    }
  }
  info["scans"] = scans;
  write_file(dir / "artwork.json", info.dump(2));
  if (!load_cached(md5)) {
    fail(Status::Failed);
  }
}

} // namespace vitrine::host

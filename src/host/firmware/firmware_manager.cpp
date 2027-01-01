// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/firmware/firmware_manager.h"

#include "common/sha1.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <iterator>
#include <set>
#include <string_view>
#include <utility>

namespace vitrine::host {

namespace {

int rank(emu::KnownDump::Status s) {
  switch (s) {
  case emu::KnownDump::Status::Ideal: return 3;
  case emu::KnownDump::Status::Acceptable: return 2;
  case emu::KnownDump::Status::Bad: return 1;
  }
  return 0;
}

const emu::KnownDump* known(const emu::FirmwareRequirement& req, const std::string& sha1) {
  for (const auto& d : req.known_dumps) {
    if (d.sha1 == sha1) {
      return &d;
    }
  }
  return nullptr;
}

std::string utf8(const std::filesystem::path& path) {
  const auto name = path.u8string();
  return {name.begin(), name.end()};
}

std::vector<std::uint8_t> read_all(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}

} // namespace

FirmwareManager::FirmwareManager(std::filesystem::path user_dir, std::filesystem::path bundled_dir,
                                 std::filesystem::path artwork_dir)
    : user_dir_(std::move(user_dir)), bundled_dir_(std::move(bundled_dir)),
      artwork_(!artwork_dir.empty() ? std::move(artwork_dir)
               : user_dir_.empty()  ? user_dir_
                                    : user_dir_.lexically_normal().parent_path() / "screen-artwork") {}

void FirmwareManager::set_override(const std::string& firmware_id, std::filesystem::path path) {
  const std::lock_guard lock(cache_mutex_);
  if (path.empty()) {
    overrides_.erase(firmware_id);
  } else {
    overrides_[firmware_id] = std::move(path);
  }
}

std::string FirmwareManager::hash_of(const std::filesystem::path& path) {
  std::error_code ec;
  const auto size = std::filesystem::file_size(path, ec);
  const auto time = std::filesystem::last_write_time(path, ec);
  if (ec) {
    return {};
  }
  return hash_of(Listed{FirmwareResolution::Source::None, path, size, time});
}

std::string FirmwareManager::hash_of(const Listed& file) {
  {
    const std::lock_guard lock(cache_mutex_);
    if (const auto it = cache_.find(file.path.native());
        it != cache_.end() && it->second.size == file.size && it->second.time == file.time) {
      return it->second.sha1;
    }
  }
  const auto bytes = read_all(file.path);
  auto sha = sha1_hex(std::as_bytes(std::span(bytes)));
  const std::lock_guard lock(cache_mutex_);
  cache_[file.path.native()] = {file.size, file.time, sha};
  return sha;
}

std::shared_ptr<const FirmwareManager::Listing> FirmwareManager::list_files() const {
  auto listing = std::make_shared<Listing>();
  const std::pair<FirmwareResolution::Source, const std::filesystem::path*> dirs[] = {
      {FirmwareResolution::Source::User, &user_dir_},
      {FirmwareResolution::Source::Bundled, &bundled_dir_},
  };
  for (const auto& [source, dir] : dirs) {
    std::error_code ec;
    if (dir->empty() || !std::filesystem::is_directory(*dir, ec)) {
      continue;
    }
    for (auto it = std::filesystem::recursive_directory_iterator(*dir, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
      std::error_code file_error;
      if (!it->is_regular_file(file_error)) {
        continue;
      }
      const auto size = it->file_size(file_error);
      const auto time = it->last_write_time(file_error);
      if (!file_error) {
        (*listing)[size].push_back({source, it->path(), size, time});
      }
    }
  }
  return listing;
}

std::shared_ptr<const FirmwareManager::Listing> FirmwareManager::recent_files() {
  constexpr std::chrono::seconds kRecent{1};
  {
    const std::lock_guard lock(cache_mutex_);
    if (recent_ && std::chrono::steady_clock::now() - recent_since_ < kRecent) {
      return recent_;
    }
  }
  auto listing = list_files();
  const std::lock_guard lock(cache_mutex_);
  recent_ = listing;
  recent_since_ = std::chrono::steady_clock::now();
  return listing;
}

FirmwareResolution FirmwareManager::resolve(const emu::FirmwareRequirement& req) {
  return resolve_all(std::span(&req, 1)).front();
}

std::vector<FirmwareResolution> FirmwareManager::resolve_all(std::span<const emu::FirmwareRequirement> requirements,
                                                             Progress* progress) {
  return resolve_from(nullptr, requirements, progress);
}

std::vector<FirmwareResolution> FirmwareManager::resolve_from(const std::shared_ptr<const Listing>& listing,
                                                              std::span<const emu::FirmwareRequirement> requirements,
                                                              Progress* progress) {
  std::map<std::string, std::filesystem::path> overrides;
  {
    const std::lock_guard lock(cache_mutex_);
    overrides = overrides_;
  }
  std::vector<FirmwareResolution> results(requirements.size());
  std::vector<std::size_t> wanted;
  std::set<std::uintmax_t> sizes;
  for (std::size_t i = 0; i < requirements.size(); ++i) {
    const auto& req = requirements[i];
    // An explicit choice wins whatever its hash (it may be a modified ROM).
    if (const auto it = overrides.find(req.id); it != overrides.end()) {
      std::error_code ec;
      if (std::filesystem::is_regular_file(it->second, ec)) {
        auto& r = results[i];
        r = {FirmwareResolution::Source::Override, it->second, hash_of(it->second), std::nullopt};
        if (const auto* d = known(req, r.sha1)) {
          r.dump = *d;
        }
        continue;
      }
    }
    wanted.push_back(i);
    for (const auto& d : req.known_dumps) {
      sizes.insert(d.size);
    }
  }
  if (sizes.empty()) {
    return results;
  }

  // The files that could be one of them; the user directory's come first.
  const auto all = listing ? listing : list_files();
  std::vector<const Listed*> candidates;
  for (const auto size : sizes) {
    if (const auto it = all->find(size); it != all->end()) {
      for (const auto& file : it->second) {
        candidates.push_back(&file);
      }
    }
  }
  if (progress != nullptr) {
    progress->total = static_cast<int>(candidates.size());
  }
  std::map<std::string, const Listed*> files; // by SHA-1
  for (const Listed* candidate : candidates) {
    if (progress != nullptr) {
      if (progress->stop) {
        return results;
      }
      ++progress->files;
    }
    files.try_emplace(hash_of(*candidate), candidate);
  }

  for (const auto i : wanted) {
    int best_rank = 0;
    bool from_user = false;
    for (const auto& d : requirements[i].known_dumps) {
      const auto it = files.find(d.sha1);
      if (it == files.end()) {
        continue;
      }
      // The best status, and a user file before a bundled one of the same status.
      const bool user = it->second->source == FirmwareResolution::Source::User;
      if (rank(d.status) > best_rank || (rank(d.status) == best_rank && user && !from_user)) {
        results[i] = {it->second->source, it->second->path, d.sha1, d};
        best_rank = rank(d.status);
        from_user = user;
      }
    }
  }
  return results;
}

std::optional<std::vector<std::uint8_t>> FirmwareManager::load(const emu::FirmwareRequirement& req) {
  return read(resolve(req));
}

std::optional<std::vector<std::uint8_t>> FirmwareManager::read(const FirmwareResolution& found) {
  if (!found.found()) {
    return std::nullopt;
  }
  return read_all(found.path);
}

emu::FirmwareProvider FirmwareManager::provider(std::span<const emu::FirmwareRequirement> requirements) {
  std::vector<emu::FirmwareRequirement> reqs(requirements.begin(), requirements.end());
  // (A core may ask for a disc's subchannel file long after it was made, so that must not need this manager.)
  return [this, reqs = std::move(reqs), folders = std::array{user_dir_, bundled_dir_}](
             std::string_view id) -> std::optional<std::vector<std::uint8_t>> {
    if (id.starts_with(emu::kSubcodeFirmware)) {
      return find_subcode(folders, id.substr(emu::kSubcodeFirmware.size()));
    }
    for (const auto& r : reqs) {
      if (r.id == id) {
        return read(resolve_from(recent_files(), std::span(&r, 1), nullptr).front());
      }
    }
    return std::nullopt;
  };
}

emu::FirmwareProvider FirmwareManager::provider(const emu::CoreFactory& core) {
  const auto items = core.artwork();
  if (items.empty()) {
    return provider(core.firmware());
  }
  // (A cartridge's sheet is asked for long after the machine was made, as a disc's file is.)
  return [files = provider(core.firmware()), artwork = artwork_,
          items = std::vector(items.begin(), items.end())](std::string_view id) {
    return id.starts_with(emu::kArtworkFile) ? artwork.load(items, id.substr(emu::kArtworkFile.size())) : files(id);
  };
}

std::optional<std::vector<std::uint8_t>> FirmwareManager::find_subcode(std::span<const std::filesystem::path> folders,
                                                                       std::string_view names) {
  constexpr std::uintmax_t kLargest = 1u << 20;
  // Letters and digits only, in one case
  const auto plain = [](std::string_view name) {
    std::string out;
    for (const unsigned char c : name) {
      if (c >= 0x80 || std::isalnum(c) != 0) {
        out.push_back(static_cast<char>(std::tolower(c)));
      }
    }
    return out;
  };
  const auto is_serial = [](std::string_view name) {
    return name.size() == 9 && name[0] == 's' &&
           std::ranges::all_of(name.substr(4), [](unsigned char c) { return std::isdigit(c) != 0; });
  };
  const auto one_pressing = [&](std::string_view stem) { // a serial and a date
    return stem.size() == 17 && is_serial(stem.substr(0, 9)) &&
           std::ranges::all_of(stem.substr(9), [](unsigned char c) { return std::isdigit(c) != 0; });
  };
  std::vector<std::pair<std::string, std::filesystem::path>> files;
  for (const auto& folder : folders) {
    std::error_code ec;
    for (auto it = std::filesystem::recursive_directory_iterator(folder, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
      const auto suffix = plain(utf8(it->path().extension()));
      std::error_code file_error;
      if ((suffix == "sbi" || suffix == "lsd") && it->is_regular_file(file_error) &&
          it->file_size(file_error) <= kLargest && !file_error) {
        files.emplace_back(plain(utf8(it->path().stem())), it->path());
      }
    }
  }
  std::ranges::sort(files); // the same choice on every machine
  const auto choose = [&](const std::string& name) -> const std::filesystem::path* {
    for (const auto& [stem, path] : files) {
      if (stem == name) {
        return &path;
      }
    }
    for (const auto& [stem, path] : files) {
      if (is_serial(name) && stem.find(name) != std::string::npos && !one_pressing(stem)) {
        return &path;
      }
    }
    return nullptr;
  };
  while (!names.empty()) {
    const auto end = std::min(names.find('|'), names.size());
    const auto name = plain(names.substr(0, end));
    names.remove_prefix(std::min(end + 1, names.size()));
    if (const auto* path = name.empty() ? nullptr : choose(name)) {
      return read_all(*path);
    }
  }
  return std::nullopt;
}

std::optional<FirmwareManager::Identified> FirmwareManager::identify(
    const std::filesystem::path& file, std::span<const emu::FirmwareRequirement> requirements) {
  std::error_code ec;
  const auto size = std::filesystem::file_size(file, ec);
  if (ec) {
    return std::nullopt;
  }
  std::string sha;
  for (const auto& req : requirements) {
    for (const auto& d : req.known_dumps) {
      if (d.size != size) {
        continue;
      }
      if (sha.empty()) {
        sha = hash_of(file);
      }
      if (d.sha1 == sha) {
        return Identified{&req, d};
      }
    }
  }
  return std::nullopt;
}

std::filesystem::path FirmwareManager::import(const std::filesystem::path& file) {
  std::filesystem::create_directories(user_dir_);
  auto dest = user_dir_ / file.filename();
  std::filesystem::copy_file(file, dest, std::filesystem::copy_options::overwrite_existing);
  return dest;
}

std::filesystem::path default_bundled_firmware_dir(const std::filesystem::path& executable_dir) {
  std::error_code ec;
  if (!executable_dir.empty()) {
    // beside the program (Windows, portable), or an installed tree's share/vitrine (Linux)
    for (const auto& dir : {executable_dir / "firmware", executable_dir / "../share/vitrine/firmware"}) {
      if (std::filesystem::is_directory(dir, ec)) {
        return dir.lexically_normal();
      }
    }
  }
  return VITRINE_SOURCE_FIRMWARE_DIR;
}

std::string describe(const emu::FirmwareRequirement& req, const FirmwareResolution& r) {
  std::string s = req.id + ": ";
  if (!r.found()) {
    return s + (req.required ? "MISSING" : "missing (optional)");
  }
  if (!r.dump) {
    s += "unknown dump";
  } else {
    switch (r.dump->status) {
    case emu::KnownDump::Status::Ideal: s += "ideal"; break;
    case emu::KnownDump::Status::Acceptable: s += "acceptable"; break;
    case emu::KnownDump::Status::Bad: s += "BAD dump"; break;
    }
  }
  const char* where = r.source == FirmwareResolution::Source::Override ? "chosen"
                      : r.source == FirmwareResolution::Source::User ? "user"
                                                                      : "bundled";
  return s + " (" + where + ": " + r.path.string() + ")";
}

} // namespace vitrine::host

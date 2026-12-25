// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/firmware/firmware_manager.h"

#include "common/sha1.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <set>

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

std::vector<std::uint8_t> read_all(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}

} // namespace

FirmwareManager::FirmwareManager(std::filesystem::path user_dir, std::filesystem::path bundled_dir)
    : user_dir_(std::move(user_dir)), bundled_dir_(std::move(bundled_dir)) {}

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
  {
    const std::lock_guard lock(cache_mutex_);
    if (const auto it = cache_.find(path); it != cache_.end() && it->second.size == size && it->second.time == time) {
      return it->second.sha1;
    }
  }
  const auto bytes = read_all(path);
  auto sha = sha1_hex(std::as_bytes(std::span(bytes)));
  const std::lock_guard lock(cache_mutex_);
  cache_[path] = {size, time, sha};
  return sha;
}

FirmwareResolution FirmwareManager::resolve(const emu::FirmwareRequirement& req) {
  return resolve_all(std::span(&req, 1)).front();
}

std::vector<FirmwareResolution> FirmwareManager::resolve_all(std::span<const emu::FirmwareRequirement> requirements,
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
  struct Found {
    FirmwareResolution::Source source;
    std::filesystem::path path;
  };
  std::vector<Found> candidates;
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
      if (!it->is_regular_file(file_error) || !sizes.contains(it->file_size(file_error))) {
        continue;
      }
      candidates.push_back({source, it->path()});
    }
  }
  if (progress != nullptr) {
    progress->total = static_cast<int>(candidates.size());
  }
  std::map<std::string, Found> files; // by SHA-1
  for (auto& candidate : candidates) {
    if (progress != nullptr) {
      if (progress->stop) {
        return results;
      }
      ++progress->files;
    }
    files.try_emplace(hash_of(candidate.path), std::move(candidate));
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
      const bool user = it->second.source == FirmwareResolution::Source::User;
      if (rank(d.status) > best_rank || (rank(d.status) == best_rank && user && !from_user)) {
        results[i] = {it->second.source, it->second.path, d.sha1, d};
        best_rank = rank(d.status);
        from_user = user;
      }
    }
  }
  return results;
}

std::optional<std::vector<std::uint8_t>> FirmwareManager::load(const emu::FirmwareRequirement& req) {
  const auto r = resolve(req);
  if (!r.found()) {
    return std::nullopt;
  }
  return read_all(r.path);
}

emu::FirmwareProvider FirmwareManager::provider(std::span<const emu::FirmwareRequirement> requirements) {
  std::vector<emu::FirmwareRequirement> reqs(requirements.begin(), requirements.end());
  return [this, reqs = std::move(reqs)](std::string_view id) -> std::optional<std::vector<std::uint8_t>> {
    for (const auto& r : reqs) {
      if (r.id == id) {
        return load(r);
      }
    }
    return std::nullopt;
  };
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

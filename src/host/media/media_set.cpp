// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/media/media_set.h"

#include "common/sha1.h"
#include "host/session.h"

#include <algorithm>
#include <cctype>
#include <optional>
#include <set>
#include <stdexcept>

namespace vitrine::host {

bool natural_less(std::string_view a, std::string_view b) {
  const auto digit = [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; };
  std::size_t i = 0;
  std::size_t j = 0;
  while (i < a.size() && j < b.size()) {
    if (digit(a[i]) && digit(b[j])) {
      // compare the numbers: skip leading zeros, then the longer is bigger, then digit by digit
      const auto start_i = i;
      const auto start_j = j;
      while (i < a.size() && digit(a[i])) {
        ++i;
      }
      while (j < b.size() && digit(b[j])) {
        ++j;
      }
      auto na = a.substr(start_i, i - start_i);
      auto nb = b.substr(start_j, j - start_j);
      na.remove_prefix(std::min(na.find_first_not_of('0'), na.size()));
      nb.remove_prefix(std::min(nb.find_first_not_of('0'), nb.size()));
      if (na.size() != nb.size()) {
        return na.size() < nb.size();
      }
      if (na != nb) {
        return na < nb;
      }
      continue;
    }
    const auto ca = std::tolower(static_cast<unsigned char>(a[i]));
    const auto cb = std::tolower(static_cast<unsigned char>(b[j]));
    if (ca != cb) {
      return ca < cb;
    }
    ++i;
    ++j;
  }
  return a.size() - i < b.size() - j;  // the shorter (a prefix of the other) first
}

void order_media(std::vector<MediaFile>& files) {
  std::ranges::stable_sort(files, [](const MediaFile& x, const MediaFile& y) {
    if (natural_less(x.name, y.name)) {
      return true;
    }
    if (natural_less(y.name, x.name)) {
      return false;
    }
    return x.path < y.path;
  });
}

MediaSetResult load_media_set(Session& session, std::size_t slot, std::span<const std::filesystem::path> paths,
                              bool add_only) {
  auto* bay = session.core().service<emu::MediaBay>();
  if (bay == nullptr || slot >= bay->slots().size()) {
    throw std::runtime_error("this machine has no such media slot");
  }
  MediaSetResult result;
  std::vector<MediaFile> files;
  for (const auto& path : paths) {
    try {
      auto read = read_media_files(path, *bay, slot);
      std::ranges::move(read, std::back_inserter(files));
    } catch (const std::exception& e) {
      result.errors.push_back(path.filename().string() + ": " + e.what());
    }
  }
  if (files.empty()) {
    throw std::runtime_error(result.errors.empty() ? "nothing to insert" : result.errors.front());
  }
  order_media(files);
  if (!bay->slots()[slot].queues) {
    files.resize(1);  // a snapshot is applied, not queued: one is all it can take
  }

  // what is queued already, by SHA-1 of the file each entry came from
  std::vector<std::string> queued;
  for (const auto source : session.queue_sources(slot)) {
    queued.push_back(source < session.media().size() ? session.media()[source].sha1 : std::string());
  }
  std::set<std::string> seen;
  std::optional<std::size_t> first_index;  // the queue entry of the first medium in order
  for (std::size_t i = 0; i < files.size(); ++i) {
    auto& f = files[i];
    std::string sha1;
    if (f.streamed) {
      const auto sampled = sampled_sha1(std::filesystem::path(std::u8string(f.path.begin(), f.path.end())));
      if (!sampled) {
        result.errors.push_back(f.name + ": could not be read");
        continue;
      }
      sha1 = std::string(kSampledMediaPrefix) + *sampled;
    } else {
      sha1 = sha1_hex(std::as_bytes(std::span(f.data)));
    }
    if (!seen.insert(sha1).second) {
      continue;  // the same medium twice in the set
    }
    if (const auto it = std::ranges::find(queued, sha1); it != queued.end()) {
      ++result.already;
      if (!first_index) {
        first_index = static_cast<std::size_t>(it - queued.begin());
        result.first = f.name;
      }
      continue;
    }
    const bool goes_in = !first_index && !add_only;
    if (!first_index) {
      result.first = f.name;
    }
    const auto before = bay->queue(slot).size();
    if (goes_in) {
      session.insert_media(slot, std::move(f));
    } else {
      session.add_media(slot, std::move(f));
    }
    if (!first_index) {
      first_index = before;
    }
    ++result.added;
    const auto now = session.queue_sources(slot);
    queued.resize(now.size(), sha1);  // the entries this file gave (a double-sided disk gives two)
  }
  // the first in order goes in, even if it was queued already
  if (!add_only && first_index && bay->current(slot) != first_index) {
    session.select_media(slot, *first_index);
  }
  return result;
}

} // namespace vitrine::host

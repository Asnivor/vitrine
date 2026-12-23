// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/look/compare.h"

#include <algorithm>
#include <format>
#include <map>
#include <utility>

namespace vitrine::media {
namespace {

constexpr std::size_t kPiece = 1u << 18;
constexpr std::uint64_t kTogether = 8; // differences no further apart are one
constexpr int kDeepest = 32;

struct Listed {
  FileEntry entry;
  std::string path;
};
void list_all(const FilingSystem& files, const FileEntry* folder, const std::string& path, int depth,
              std::multimap<std::string, Listed>& out) {
  for (auto& e : files.list(folder)) {
    const auto own = path + e.name;
    if (e.folder && depth < kDeepest) {
      list_all(files, &e, own + "/", depth + 1, out);
    }
    out.emplace(upper(own), Listed{std::move(e), own});
  }
}

FileCompared compared(const FilingSystem& first, const Listed& a, const FilingSystem& second, const Listed& b) {
  FileCompared out{a.path, a.entry.folder, FileCompared::Result::Same, {}};
  if (a.entry.folder || b.entry.folder) {
    if (a.entry.folder != b.entry.folder) {
      out.result = FileCompared::Result::Different;
      out.about = "a folder on one, a file on the other";
    }
    return out;
  }
  const auto one = first.read(a.entry), two = second.read(b.entry);
  const auto bytes = compare_bytes(MemorySource(one.bytes), MemorySource(two.bytes), 1);
  if (bytes.first_size != bytes.second_size) {
    out.about = std::format("{} bytes, and {}", bytes.first_size, bytes.second_size);
  }
  if (bytes.different != 0) {
    out.about += std::format("{}{} byte{}, from &{:X}", out.about.empty() ? "" : "; ", bytes.different,
                             bytes.different == 1 ? " differs" : "s differ", bytes.ranges.front().offset);
  }
  if (!one.whole() || !two.whole()) {
    out.about += std::string(out.about.empty() ? "" : "; ") + "damaged on the " + (one.whole() ? "second" : "first");
  }
  if (!out.about.empty()) {
    out.result = FileCompared::Result::Different;
  } else if (!a.entry.date.empty() && !b.entry.date.empty() && a.entry.date != b.entry.date) {
    out.about = "another date"; // the same file for all that
  }
  return out;
}

} // namespace

BytesCompared compare_bytes(const Source& first, const Source& second, std::size_t most_ranges,
                            const std::atomic<bool>* stop) {
  BytesCompared out;
  out.first_size = first.size();
  out.second_size = second.size();
  const auto both = std::min(out.first_size, out.second_size);
  std::vector<std::uint8_t> a, b;
  for (std::uint64_t at = 0; at < both && (stop == nullptr || !*stop); at += a.size()) {
    a.resize(static_cast<std::size_t>(std::min<std::uint64_t>(kPiece, both - at)));
    b.resize(a.size());
    (void)first.read(at, a);
    (void)second.read(at, b);
    if (a == b) {
      continue;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
      if (a[i] == b[i]) {
        continue;
      }
      ++out.different;
      const auto place = at + i;
      if (!out.ranges.empty() && place - (out.ranges.back().offset + out.ranges.back().length) < kTogether) {
        out.ranges.back().length = place + 1 - out.ranges.back().offset;
      } else if (out.ranges.size() < most_ranges) {
        out.ranges.push_back({place, 1});
      } else {
        out.more = true;
      }
    }
  }
  return out;
}

std::vector<FileCompared> compare_files(const FilingSystem& first, const FilingSystem& second,
                                        const std::atomic<bool>* stop) {
  std::multimap<std::string, Listed> a, b;
  list_all(first, nullptr, "", 0, a);
  list_all(second, nullptr, "", 0, b);
  std::vector<FileCompared> out;
  for (const auto& [name, file] : a) {
    if (stop != nullptr && *stop) {
      return out;
    }
    if (const auto it = b.find(name); it != b.end()) {
      out.push_back(compared(first, file, second, it->second));
      b.erase(it);
    } else {
      out.push_back({file.path, file.entry.folder, FileCompared::Result::FirstOnly, {}});
    }
  }
  for (const auto& [name, file] : b) {
    out.push_back({file.path, file.entry.folder, FileCompared::Result::SecondOnly, {}});
  }
  std::ranges::stable_partition(out, [](const auto& f) { return f.result != FileCompared::Result::Same; });
  return out;
}

} // namespace vitrine::media

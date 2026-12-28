// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// TI-99/4A Disk Manager: 256-byte sectors numbered from zero. Sector zero holds the disk name and geometry; sector
// one has sector pointers to descriptors. A descriptor lists name, flags and three-byte clusters.

#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <format>
#include <set>

namespace vitrine::media {
namespace {

constexpr std::size_t kSector = 256;

struct Cluster {
  std::uint64_t first = 0;
  std::uint64_t sectors = 0;
};

class Ti99Dos : public FilingSystem {
public:
  explicit Ti99Dos(std::shared_ptr<const Source> source) : source_(std::move(source)) {
    boot_ = source_->bytes(0, kSector);
    const auto sectors = be16(boot_, 10);
    sectors_ = sectors;
    // the numbers of tracks and sides are often left at 0, and an image may be larger than its disk
    if (sectors < 2 || source_->size() < sectors_ * kSector || boot_[13] != 'D' || boot_[14] != 'S' ||
        boot_[15] != 'K' || !printable(0, 10, boot_)) {
      return;
    }
    free_bytes_ = 0;
    for (std::uint64_t n = 0; n < sectors && 56 + n / 8 < boot_.size(); ++n) {
      if ((boot_[56 + n / 8] & static_cast<std::uint8_t>(1u << (n & 7))) == 0) {
        ++free_bytes_;
      }
    }
    directory_ = source_->bytes(kSector, kSector);
    std::set<std::uint32_t> seen_descriptors;
    for (std::size_t at = 0; at + 2 <= directory_.size(); at += 2) {
      const auto descriptor = be16(directory_, at);
      if (descriptor == 0) {
        good_ = true;
        return;
      }
      if (descriptor >= sectors || !seen_descriptors.insert(descriptor).second) {
        return;
      }
      const auto d = source_->bytes(static_cast<std::uint64_t>(descriptor) * kSector, kSector);
      if (!printable(0, 10, d)) {
        return;
      }
      if (!parse_clusters(d)) {
        return;
      }
    }
    good_ = true; // all 128 names used
  }

  [[nodiscard]] bool plausible() const { return good_; }
  [[nodiscard]] std::string name() const override { return "TI-99 DOS"; }
  [[nodiscard]] std::string label() const override { return padded(boot_, 0, 10, ' '); }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override { return free_bytes_ * kSector; }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/) const override {
    std::vector<FileEntry> out;
    for (std::size_t at = 0; at + 2 <= directory_.size(); at += 2) {
      const auto descriptor = be16(directory_, at);
      if (descriptor == 0) {
        break;
      }
      const auto d = source_->bytes(static_cast<std::uint64_t>(descriptor) * kSector, kSector);
      FileEntry file;
      file.name = padded(d, 0, 10, ' ');
      file.where = descriptor;
      const auto flags = d[12];
      const auto sectors = be16(d, 14);
      if ((flags & 0x01) != 0) {
        file.kind = "PROGRAM";
        const auto last = d[16];
        file.size = sectors == 0 ? 0 : (sectors - 1) * kSector + (last == 0 ? kSector : last);
      } else {
        file.kind =
            std::format("{}/{} {}", (flags & 0x02) != 0 ? "INT" : "DIS", (flags & 0x80) != 0 ? "VAR" : "FIX", d[17]);
        file.size = sectors * kSector;
      }
      file.attributes = (flags & 0x08) != 0 ? "read-only" : "";
      out.push_back(std::move(file));
    }
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    FileData data;
    const auto d = source_->bytes(static_cast<std::uint64_t>(file.where) * kSector, kSector);
    const auto clusters = parse_clusters(d);
    std::set<std::uint64_t> seen;
    for (const auto& cluster : clusters.value_or(std::vector<Cluster>{})) {
      for (std::uint64_t n = 0; n < cluster.sectors; ++n) {
        const auto sector = cluster.first + n;
        if (sector >= sectors_ || !seen.insert(sector).second) {
          data.problem = "its sector cluster is damaged";
          continue;
        }
        const auto count = std::min<std::uint64_t>(kSector, file.size - data.bytes.size());
        if (count == 0) {
          break;
        }
        std::vector<std::uint8_t> bytes(kSector);
        if (!source_->read(sector * kSector, bytes)) {
          data.bad.push_back({data.bytes.size(), static_cast<std::uint64_t>(count)});
        }
        data.bytes.insert(data.bytes.end(), bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(count));
      }
    }
    if (data.bytes.size() < file.size) {
      data.problem = data.problem.empty() ? "its clusters are shorter than its length" : data.problem;
    }
    return data;
  }

private:
  [[nodiscard]] static bool printable(std::size_t at, std::size_t count, std::span<const std::uint8_t> data) {
    if (at + count > data.size()) {
      return false;
    }
    for (std::size_t i = at; i < at + count; ++i) {
      if (data[i] != ' ' && (data[i] < 0x20 || data[i] >= 0x7F)) {
        return false;
      }
    }
    return true;
  }

  [[nodiscard]] static std::string padded(std::span<const std::uint8_t> data, std::size_t at, std::size_t count,
                                          char padding) {
    std::string out;
    for (std::size_t i = at; i < at + count; ++i) {
      out += static_cast<char>(data[i] == static_cast<std::uint8_t>(padding) ? ' ' : data[i]);
    }
    out.erase(out.find_last_not_of(' ') + 1);
    return out;
  }

  [[nodiscard]] std::optional<std::vector<Cluster>> parse_clusters(std::span<const std::uint8_t> d) const {
    std::vector<Cluster> out;
    std::uint64_t previous_end = 0;
    for (std::size_t at = 28; at + 3 <= d.size(); at += 3) {
      const auto b0 = d[at], b1 = d[at + 1], b2 = d[at + 2];
      if (b0 == 0 && b1 == 0 && b2 == 0) {
        return out;
      }
      const std::uint64_t first = b0 + (b1 & 0x0F) * 256;
      const std::uint64_t last_in_file = (b1 >> 4) + b2 * 16;
      if (first >= sectors_ || last_in_file < previous_end) {
        return std::nullopt;
      }
      const std::uint64_t count = last_in_file - previous_end + 1;
      if (first + count > sectors_) {
        return std::nullopt;
      }
      out.push_back({first, count});
      previous_end = last_in_file + 1;
    }
    return std::nullopt;
  }

  std::shared_ptr<const Source> source_;
  std::vector<std::uint8_t> boot_;
  std::vector<std::uint8_t> directory_;
  std::uint64_t sectors_ = 0;
  std::uint64_t free_bytes_ = 0;
  bool good_ = false;
};

} // namespace

std::unique_ptr<FilingSystem> open_ti99_dos(std::shared_ptr<const Source> source) {
  if (source->size() < kSector * 2) {
    return nullptr;
  }
  auto files = std::make_unique<Ti99Dos>(std::move(source));
  return files->plausible() ? std::move(files) : nullptr;
}

} // namespace vitrine::media

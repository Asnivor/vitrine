// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// TI-99/4A Disk Manager: 256-byte sectors numbered from zero. Sector zero holds the disk name and geometry; sector
// one has sector pointers to descriptors, in the order of the files' names: the disk controller's program finds a file
// by halving. A descriptor lists name, flags and three-byte clusters.

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <charconv>
#include <format>
#include <set>
#include <stdexcept>

namespace vitrine::media {
namespace {

constexpr std::size_t kSector = 256;
constexpr std::size_t kMap = 56, kMostSectors = (kSector - kMap) * 8; // of sector zero: a bit for each sector
constexpr std::size_t kFirstData = 34; // files start here, and their descriptors go below, while there is room
constexpr std::size_t kClusters = 28, kMostClusters = 75;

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

  // A larger disk's map has a bit for two sectors or more.
  [[nodiscard]] bool can_change() const override { return sectors_ <= kMostSectors; }

  std::string add(EditSource& disk, const FileEntry* /*folder*/, const NewFile& file) const override {
    const auto name = new_name(file.name, {});
    auto files = descriptors();
    if (files.size() >= kSector / 2 - 1) {
      throw std::runtime_error("the disk holds 127 files, and it has them");
    }
    std::vector<std::uint8_t> d(kSector);
    std::ranges::copy(name, d.begin());
    auto data = file.bytes;
    set_kind(d, file.kind, data);
    const auto need = data.size() / kSector;
    auto boot = boot_;
    const auto descriptor = take(boot, 2);
    std::size_t clusters = 0;
    for (std::size_t n = 0, last = 0; n < need; ++n) {
      const auto sector = take(boot, kFirstData);
      disk.write(*source_, sector * kSector, std::span(data).subspan(n * kSector, kSector));
      if (n == 0 || sector != last + 1) {
        if (++clusters > kMostClusters) {
          throw std::runtime_error("the room on the disk is in too many pieces");
        }
        d[kClusters + clusters * 3 - 3] = static_cast<std::uint8_t>(sector);
        d[kClusters + clusters * 3 - 2] = static_cast<std::uint8_t>(sector >> 8);
      }
      const auto at = kClusters + clusters * 3 - 2; // where it goes on to in the file
      d[at] = static_cast<std::uint8_t>((d[at] & 0x0F) | (n & 0x0F) << 4);
      d[at + 1] = static_cast<std::uint8_t>(n >> 4);
      last = sector;
    }
    disk.write(*source_, descriptor * kSector, d);
    files.push_back({name, descriptor});
    save(disk, boot, std::move(files));
    return padded(d, 0, kName, ' ');
  }

  void remove(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file) const override {
    const auto clusters = parse_clusters(source_->bytes(file.where * kSector, kSector));
    if (!clusters) {
      throw std::runtime_error("the file's list of sectors is damaged, so deleting it isn't safe");
    }
    auto boot = boot_;
    release(boot, file.where);
    for (const auto& cluster : *clusters) {
      for (std::uint64_t n = 0; n < cluster.sectors; ++n) {
        release(boot, cluster.first + n);
      }
    }
    auto files = descriptors();
    std::erase_if(files, [&](const auto& f) { return f.second == file.where; });
    save(disk, boot, std::move(files));
  }

  std::string rename(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file,
                     std::string_view wanted) const override {
    const auto name = new_name(wanted, file.name);
    disk.write(*source_, file.where * kSector, std::span(reinterpret_cast<const std::uint8_t*>(name.data()), kName));
    auto files = descriptors();
    for (auto& f : files) {
      f.first = f.second == file.where ? name : f.first;
    }
    save(disk, boot_, std::move(files));
    return name.substr(0, name.find(' '));
  }

  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    BlockUse use(sectors_, "sector");
    use.reserve(0, 2); // sector zero and the directory

    for (std::size_t at = 0; at + 2 <= directory_.size(); at += 2) {
      const auto descriptor = be16(directory_, at);
      if (descriptor == 0) {
        break;
      }
      const auto path = padded(source_->bytes(descriptor * kSector, kName), 0, kName, ' ');
      use.reserve(descriptor, 1);
      const auto d = source_->bytes(descriptor * kSector, kSector);
      const auto clusters = parse_clusters(d);
      if (!clusters) {
        faults.add(path, "its chain of sectors doesn't end, or leads off the disk");
        continue;
      }
      std::set<std::uint64_t> seen;
      bool went_past_end = false, looped = false;
      for (const auto& cluster : *clusters) {
        for (std::uint64_t n = 0; n < cluster.sectors; ++n) {
          const auto sector = cluster.first + n;
          if (sector >= sectors_) {
            if (!went_past_end) {
              faults.add(path, "it goes past the end of the disk");
            }
            went_past_end = true;
            continue;
          }
          if (!seen.insert(sector).second) {
            if (!looped) {
              faults.add(path, "its chain of sectors loops");
            }
            looped = true;
            continue;
          }
          (void)use.claim(sector, path);
        }
      }
    }

    use.note_shared(faults, false);
    if (!faults.found().empty()) { // what is free can't be told
      return;
    }

    const auto mapped = std::min<std::uint64_t>(sectors_, kMostSectors);
    if (use.compare_map(faults, 0, mapped, [&](std::uint64_t sector) {
          return (boot_[kMap + sector / 8] & static_cast<std::uint8_t>(1u << (sector & 7))) == 0;
        })) {
      auto boot = boot_;
      for (std::uint64_t sector = 0; sector < mapped; ++sector) {
        const auto bit = static_cast<std::uint8_t>(1u << (sector & 7));
        auto& byte = boot[kMap + sector / 8];
        byte = static_cast<std::uint8_t>(use.taken(sector) ? byte | bit : byte & ~bit);
      }
      faults.disk().write(*source_, 0, boot);
    }
  }

private:
  static constexpr std::size_t kName = 10;
  using Descriptors = std::vector<std::pair<std::string, std::uint64_t>>; // names of ten letters, and their sectors

  [[nodiscard]] Descriptors descriptors() const {
    Descriptors out;
    for (std::size_t at = 0; at + 2 <= directory_.size() && be16(directory_, at) != 0; at += 2) {
      const std::uint64_t sector = be16(directory_, at);
      const auto name = source_->bytes(sector * kSector, kName);
      out.emplace_back(std::string(name.begin(), name.end()), sector);
    }
    return out;
  }
  void save(EditSource& disk, std::span<const std::uint8_t> boot, Descriptors files) const {
    std::ranges::sort(files);
    std::vector<std::uint8_t> directory(kSector);
    for (std::size_t n = 0; n < files.size(); ++n) {
      put_be16(directory, n * 2, files[n].second);
    }
    disk.write(*source_, 0, boot);
    disk.write(*source_, kSector, directory);
  }
  [[nodiscard]] std::string new_name(std::string_view wanted, std::string_view but) const {
    auto name = upper(plain_letters(wanted, ".")).substr(0, kName);
    if (name.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    const auto shown = name;
    for (const auto& f : list(nullptr)) {
      if (f.name == shown && f.name != but) {
        throw std::runtime_error("there is a file called \"" + f.name + "\" on it already");
      }
    }
    name.resize(kName, ' ');
    return name;
  }
  // The first free sector from `from` on, or before it if there is none.
  [[nodiscard]] std::uint64_t take(std::span<std::uint8_t> boot, std::uint64_t from) const {
    for (std::uint64_t i = 0; i < sectors_; ++i) {
      const auto n = (from + i) % sectors_;
      auto& bits = boot[kMap + n / 8];
      if ((bits >> (n % 8) & 1) == 0) {
        bits |= static_cast<std::uint8_t>(1u << (n % 8));
        return n;
      }
    }
    throw std::runtime_error("there isn't enough room on the disk");
  }
  static void release(std::span<std::uint8_t> boot, std::uint64_t n) {
    boot[kMap + n / 8] &= static_cast<std::uint8_t>(~(1u << (n % 8)));
  }
  // A program ("PROGRAM"), or records as list() names them ("DIS/VAR 80"). `data` is filled up to whole sectors.
  static void set_kind(std::span<std::uint8_t> d, const std::string& kind, std::vector<std::uint8_t>& data) {
    const auto size = data.size();
    data.resize((size + kSector - 1) / kSector * kSector);
    const auto sectors = data.size() / kSector;
    put_be16(d, 14, sectors);
    const auto space = kind.rfind(' ');
    unsigned length = 0;
    if (space != std::string::npos && kind.find('/') == 3) {
      (void)std::from_chars(kind.data() + space + 1, kind.data() + kind.size(), length);
    }
    if (length == 0 || length > 255) {
      d[12] = 0x01;
      d[16] = static_cast<std::uint8_t>(size % kSector);
      return;
    }
    const bool variable = kind.find("VAR") != std::string::npos;
    d[12] = static_cast<std::uint8_t>((kind.starts_with("INT") ? 0x02 : 0) | (variable ? 0x80 : 0));
    d[13] = static_cast<std::uint8_t>(variable ? 255 / (length + 1) : 256 / length);
    d[17] = static_cast<std::uint8_t>(length);
    put_le16(d, 18, variable ? sectors : sectors * d[13]);
    if (variable && sectors != 0) { // FFh is after the last record
      const auto last = std::span(data).last(kSector);
      std::size_t end = 0;
      while (end < kSector - 1 && last[end] != 0xFF) {
        end += last[end] + std::size_t{1};
      }
      d[16] = static_cast<std::uint8_t>(end < kSector ? end : 0);
    }
  }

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

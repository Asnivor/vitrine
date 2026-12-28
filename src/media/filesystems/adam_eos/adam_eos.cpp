// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <array>
#include <format>

// Coleco Adam EOS: 1024-byte blocks. Block 1 starts the directory, with 39 entries of 26 bytes per block. The first
// entry is the volume; file names end in 03h and the entry carries a contiguous block run and the date.

namespace vitrine::media {
namespace {

constexpr std::size_t kBlock = 1024, kEntry = 26, kPerBlock = 39;

// A floppy's image has each track's eight sectors in the order that the drive meets them, five apart.
class FloppyOrder : public Source {
public:
  explicit FloppyOrder(std::shared_ptr<const Source> image) : image_(std::move(image)) {}
  [[nodiscard]] std::uint64_t size() const override { return image_->size(); }
  bool read(std::uint64_t offset, std::span<std::uint8_t> out) const override {
    bool good = true;
    while (!out.empty()) {
      const auto count = std::min<std::size_t>(out.size(), kSector - offset % kSector);
      good = image_->read(place(offset), out.first(count)) && good;
      out = out.subspan(count);
      offset += count;
    }
    return good;
  }
  [[nodiscard]] std::uint64_t where(std::uint64_t offset) const override { return image_->where(place(offset)); }

private:
  static constexpr std::size_t kSector = 512, kTrack = 8;
  static std::uint64_t place(std::uint64_t offset) {
    const auto n = offset / kSector;
    return (n / kTrack * kTrack + n % kTrack * 5 % kTrack) * kSector + offset % kSector;
  }

  std::shared_ptr<const Source> image_;
};

class AdamEos : public FilingSystem {
public:
  explicit AdamEos(std::shared_ptr<const Source> source) : source_(std::move(source)) {}

  [[nodiscard]] bool plausible() {
    if (source_->size() < 2 * kBlock) {
      return false;
    }
    const auto volume = source_->bytes(kBlock, kEntry);
    if (volume.size() != kEntry || volume[13] != 0x55 || volume[14] != 0xAA || volume[15] != 0x00 ||
        volume[16] != 0xFF) {
      return false;
    }
    directory_blocks_ = volume[12] & 0x7F;
    total_blocks_ = le16(volume, 17);
    if (directory_blocks_ < 1 || directory_blocks_ > 64 || total_blocks_ < 2) { // disks often name a tape's 255 blocks
      return false;
    }
    const std::optional<std::string> volume_name = name_at(volume, 12, true);
    if (!volume_name) {
      return false;
    }
    label_ = *volume_name;
    directory_ = source_->bytes(kBlock, directory_blocks_ * kBlock);
    if (directory_.size() != directory_blocks_ * kBlock) {
      return false;
    }
    bool ended = false;
    for (std::size_t slot = 1; slot < directory_blocks_ * kPerBlock; ++slot) {
      const std::size_t at = slot / kPerBlock * kBlock + slot % kPerBlock * kEntry;
      if (at + kEntry > directory_.size()) {
        break;
      }
      const auto entry = std::span(directory_).subspan(at, kEntry);
      if (!name_at(entry, 12, false)) {
        return false;
      }
      if ((entry[12] & 1) != 0) { // "BLOCKS LEFT"
        free_bytes_ = le16(entry, 17) * kBlock;
        ended = true;
        break;
      }
      const std::uint64_t used = le16(entry, 19);
      if ((entry[12] & 4) == 0 && (used > le16(entry, 17) || le32(entry, 13) + used > total_blocks_)) {
        return false;
      }
    }
    if (!ended) {
      return false;
    }
    return true;
  }

  [[nodiscard]] std::string name() const override { return "Adam EOS"; }
  [[nodiscard]] std::string label() const override { return label_; }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override { return free_bytes_; }
  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/) const override {
    std::vector<FileEntry> out;
    for (std::size_t slot = 1; slot < directory_blocks_ * kPerBlock; ++slot) {
      const std::size_t at = slot / kPerBlock * kBlock + slot % kPerBlock * kEntry;
      if (at + kEntry > directory_.size()) {
        break;
      }
      const auto entry = std::span(directory_).subspan(at, kEntry);
      const unsigned attributes = entry[12];
      if ((attributes & 1) != 0) {
        break;
      }
      std::string name = name_at(entry, 12, false).value_or("");
      if ((attributes & 4) != 0 || ((attributes & 8) != 0 && (name == "BOOT" || name == "DIRECTORY"))) {
        continue;
      }
      FileEntry file;
      const bool basic = name.size() >= 1 && (name.back() == 'A' || name.back() == 'a');
      const bool binary = name.size() >= 1 && (name.back() == 'H' || name.back() == 'h');
      if (basic || binary) {
        const char kind = name.back();
        name.pop_back();
        file.kind = kind == 'A' ? "BASIC" : kind == 'H' ? "binary" : kind == 'a' ? "BASIC, backup" : "binary, backup";
      }
      file.name = name;
      const std::uint64_t first = le32(entry, 13);
      const std::uint64_t used = le16(entry, 19);
      const auto last_bytes = std::min<std::uint64_t>(le16(entry, 21), kBlock); // copiers leave rubbish
      file.where = first * kBlock;
      file.size = used == 0 ? 0 : (used - 1) * kBlock + last_bytes;
      file.attributes = attributes_text(attributes);
      const unsigned year = entry[23];
      const unsigned month = entry[24];
      const unsigned day = entry[25];
      if (year != 0 && month >= 1 && month <= 12 && day >= 1 && day <= 31) {
        file.date = std::format("{}-{:02}-{:02}", (year < 70 ? 2000 : 1900) + year, month, day);
      }
      out.push_back(std::move(file));
    }
    return out;
  }
  [[nodiscard]] FileData read(const FileEntry& file) const override {
    return read_run(*source_, file.where, file.size);
  }

private:
  [[nodiscard]] static std::optional<std::string> name_at(std::span<const std::uint8_t> entry, std::size_t limit,
                                                          bool require_03) {
    // 03h ends a name; a few programs' end in another control code, and rubbish may follow
    std::string name;
    while (name.size() < limit && entry[name.size()] >= 0x20) {
      name += static_cast<char>(entry[name.size()]);
    }
    if (name.empty() || name.size() == limit || (require_03 && entry[name.size()] != 0x03)) {
      return std::nullopt;
    }
    std::string shown;
    for (const char c : name) {
      shown += c < 0x7F && c >= 0x20 ? std::string(1, c) : std::format("{{{:02X}}}", static_cast<std::uint8_t>(c));
    }
    return shown;
  }

  [[nodiscard]] static std::string attributes_text(unsigned attributes) {
    std::string out;
    const auto add = [&](std::string_view text) {
      if (!out.empty()) {
        out += ", ";
      }
      out += text;
    };
    if ((attributes & 0x80) != 0) {
      add("locked");
    }
    if ((attributes & 0x40) != 0) {
      add("write-protected");
    }
    if ((attributes & 0x20) != 0) {
      add("read-protected");
    }
    if ((attributes & 0x08) != 0) {
      add("system");
    }
    if ((attributes & 0x02) != 0) {
      add("execute-protected");
    }
    return out;
  }

  std::shared_ptr<const Source> source_;
  std::vector<std::uint8_t> directory_;
  std::string label_;
  std::uint64_t free_bytes_ = 0, total_blocks_ = 0;
  unsigned directory_blocks_ = 0;
};

} // namespace

std::unique_ptr<FilingSystem> open_adam_eos(std::shared_ptr<const Source> source) {
  if (source->size() < 2 * kBlock) {
    return nullptr;
  }
  // a small directory looks right in either order, so the size decides which is tried first
  const std::shared_ptr<const Source> floppy = std::make_shared<FloppyOrder>(source);
  const bool disk = source->size() == 160 * kBlock || source->size() == 320 * kBlock;
  for (const auto& order : {disk ? floppy : source, disk ? source : floppy}) {
    auto files = std::make_unique<AdamEos>(order);
    if (files->plausible()) {
      return files;
    }
  }
  return nullptr;
}

} // namespace vitrine::media

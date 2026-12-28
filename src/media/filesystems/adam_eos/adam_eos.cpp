// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <format>
#include <stdexcept>

// Coleco Adam EOS: 1024-byte blocks. Block 1 starts the directory, with 39 entries of 26 bytes per block. The first
// entry is the volume; file names end in 03h and the entry carries a contiguous block run and the date.

namespace vitrine::media {
namespace {

constexpr std::size_t kBlock = 1024, kEntry = 26, kPerBlock = 39;
constexpr std::uint8_t kLast = 0x01, kDeleted = 0x04, kUser = 0x10; // of a file's attributes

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
        last_ = slot;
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
      file.more = slot;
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

  [[nodiscard]] bool can_change() const override { return true; }

  // A file goes in the place of a deleted one that is large enough, as EOS has it, or else after the last.
  std::string add(EditSource& disk, const FileEntry* /*folder*/, const NewFile& file) const override {
    const auto name = new_name(file.name, file.kind.starts_with("binary") ? 'H' : 'A', {});
    const auto used = (file.bytes.size() + kBlock - 1) / kBlock, need = std::max<std::size_t>(used, 1);
    auto d = directory_;
    std::size_t slot = 1;
    while (slot < last_ && ((entry(d, slot)[12] & kDeleted) == 0 || le16(entry(d, slot), 17) < need)) {
      ++slot;
    }
    const auto e = entry(d, slot);
    if (slot == last_) {
      const std::uint64_t start = le32(e, 13), room = le16(e, 17);
      if (need > room) {
        throw std::runtime_error("there isn't enough room on the disk");
      }
      if (last_ + 1 >= directory_blocks_ * kPerBlock) {
        throw std::runtime_error("the disk's directory is full");
      }
      std::ranges::copy(e, entry(d, last_ + 1).begin()); // "BLOCKS LEFT" moves on
      put_left(entry(d, last_ + 1), start + need, room - need);
      put_le16(e, 17, need);
    }
    std::ranges::fill(e.first(12), std::uint8_t{0});
    std::ranges::copy(name, e.begin());
    e[name.size()] = 0x03;
    e[12] = kUser;
    put_le16(e, 19, used);
    put_le16(e, 21, file.bytes.empty() ? 0 : (file.bytes.size() - 1) % kBlock + 1);
    unsigned year = 0, month = 0, day = 0;
    (void)std::sscanf(file.date.c_str(), "%4u-%2u-%2u", &year, &month, &day);
    e[23] = static_cast<std::uint8_t>(year % 100);
    e[24] = static_cast<std::uint8_t>(month);
    e[25] = static_cast<std::uint8_t>(day);
    auto data = file.bytes;
    data.resize(used * kBlock);
    disk.write(*source_, std::uint64_t{le32(e, 13)} * kBlock, data);
    disk.write(*source_, kBlock, d);
    return name.substr(0, name.size() - 1);
  }

  void remove(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file) const override {
    auto d = directory_;
    entry(d, file.more)[12] |= kDeleted;
    // the last ones' room goes back to what is left
    auto last = last_;
    std::uint64_t start = le32(entry(d, last), 13), room = le16(entry(d, last), 17);
    while (last > 1 && (entry(d, last - 1)[12] & kDeleted) != 0) {
      const auto e = entry(d, --last);
      room += le16(e, 17);
      start = le32(e, 13);
    }
    if (last != last_) {
      std::ranges::copy(entry(d, last_), entry(d, last).begin());
      put_left(entry(d, last), start, room);
      for (auto slot = last + 1; slot <= last_; ++slot) {
        std::ranges::fill(entry(d, slot), std::uint8_t{0});
      }
    }
    disk.write(*source_, kBlock, d);
  }

  std::string rename(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file,
                     std::string_view wanted) const override {
    auto d = directory_;
    const auto e = entry(d, file.more);
    const auto old = name_at(e, 12, false).value_or("A");
    const bool typed = !file.kind.empty();
    const auto name = new_name(wanted, typed ? old.back() : 'A', file.name);
    std::ranges::fill(e.first(12), std::uint8_t{0});
    std::ranges::copy(name, e.begin());
    e[name.size()] = 0x03;
    disk.write(*source_, kBlock, d);
    return name.substr(0, name.size() - 1);
  }

  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    const auto blocks = source_->size() / kBlock;
    const auto total = std::min<std::uint64_t>(total_blocks_, blocks);
    BlockUse use(total, "block");
    use.reserve(0, 1 + directory_blocks_);

    auto directory = directory_;
    std::uint64_t end = 1 + directory_blocks_;
    for (std::size_t slot = 1; slot < last_; ++slot) {
      const auto e = entry(directory, slot);
      if ((e[12] & kDeleted) != 0) { // it keeps its room, for a file that fits
        end = std::max<std::uint64_t>(end, le32(e, 13) + le16(e, 17));
        continue;
      }
      const auto name = name_at(e, 12, false).value_or("");
      if ((e[12] & 0x08) != 0 && (name == "BOOT" || name == "DIRECTORY")) {
        continue;
      }
      const std::uint64_t start = le32(e, 13);
      std::uint64_t used = le16(e, 19);
      std::string path = name;
      if (!path.empty() && (path.back() == 'A' || path.back() == 'H' || path.back() == 'a' || path.back() == 'h')) {
        path.pop_back();
      }
      if (used != 0 && (start >= total || used > total - start)) {
        const std::uint64_t left = start < total ? total - start : 0;
        if (faults.add(path, "it goes on past the end of the disk", "its length is put right")) {
          put_le16(e, 17, left);
          put_le16(e, 19, left);
          put_le16(e, 21, left == 0 ? 0 : kBlock);
          faults.disk().write(*source_, kBlock, directory);
        }
        used = left;
      }
      end = std::max<std::uint64_t>(end, start + std::max<std::uint64_t>(used, le16(e, 17)));
      for (std::uint64_t block = 0; block < used && start < total; ++block) {
        (void)use.claim(start + block, path);
      }
    }
    use.note_shared(faults, false);
    if (!faults.found().empty()) { // what is free can't be told
      return;
    }

    end = std::min(end, total);
    const auto left = entry(directory, last_);
    const std::uint64_t at = le32(left, 13);
    const std::uint64_t room = le16(left, 17);
    if (at != end || room != total - end) {
      if (faults.add_minor({}, "its BLOCKS LEFT entry doesn't count the room at the end of the disk",
                           "the room is counted again")) {
        put_left(left, end, total - end);
        faults.disk().write(*source_, kBlock, directory);
      }
    }
  }

private:
  [[nodiscard]] static std::span<std::uint8_t> entry(std::vector<std::uint8_t>& directory, std::size_t slot) {
    return std::span(directory).subspan(slot / kPerBlock * kBlock + slot % kPerBlock * kEntry, kEntry);
  }
  static void put_left(std::span<std::uint8_t> e, std::uint64_t start, std::uint64_t room) {
    put_le16(e, 13, start);
    put_le16(e, 15, start >> 16);
    put_le16(e, 17, room);
  }
  // Up to ten letters, and the one that says what sort of file it is.
  [[nodiscard]] std::string new_name(std::string_view wanted, char type, std::string_view but) const {
    const auto shown = plain_letters(wanted, "").substr(0, 10);
    if (shown.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    for (const auto& f : list(nullptr)) {
      if (f.name == shown && f.name != but) {
        throw std::runtime_error("there is a file called \"" + f.name + "\" on it already");
      }
    }
    return shown + type;
  }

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
  std::size_t last_ = 0; // the entry of what is left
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

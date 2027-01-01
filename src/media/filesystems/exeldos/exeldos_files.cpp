// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/exeldos/exeldos.h"
#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstddef>
#include <format>
#include <memory>
#include <optional>
#include <stdexcept>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// ExelDOS, of the EXL 100's Exeldisk (devices/storage/floppy/formats/exeldos). A file's length is known to the unit of 512
// bytes, or by its records.

namespace vitrine::media {
namespace {

using devices::ExelDos;
using devices::ExelDosFile;

class ExelDosFiles : public FilingSystem {
public:
  explicit ExelDosFiles(std::shared_ptr<const Source> source)
      : source_(std::move(source)), disk_(source_->bytes(0, static_cast<std::size_t>(source_->size()))),
        files_(devices::exeldos_files(disk_)) {}

  [[nodiscard]] std::string name() const override { return "ExelDOS"; }
  [[nodiscard]] std::string startup_command() const override {
    for (const ExelDosFile& file : files_) {
      if (file.name != "INIT" || file.extension != "SYS") {
        continue;
      }
      const auto lines = devices::exeldos_read(disk_, file);
      const std::string text(lines.begin(), lines.end());
      if (const auto at = text.find("RUN="); at != std::string::npos) {
        return text.substr(at + 4, text.find('\0', at) - at - 4);
      }
    }
    return {};
  }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    std::uint64_t free = 0;
    for (std::size_t unit = 0; unit < units(); ++unit) {
      free += devices::exeldos_unit_taken(disk_, unit) ? 0 : ExelDos::kUnit;
    }
    return free;
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/ = nullptr) const override {
    std::vector<FileEntry> out;
    for (std::size_t i = 0; i < files_.size(); ++i) {
      const ExelDosFile& file = files_[i];
      FileEntry f;
      f.name = file.extension.empty() ? text(file.name) : text(file.name) + "." + text(file.extension);
      f.kind = std::format("{} of {} bytes{}", file.records, file.record_length, file.relative ? ", in any order" : "");
      f.attributes = file.write_protected ? "read-only" : file.delete_protected ? "can't be deleted" : "";
      f.size = file.units() * ExelDos::kUnit;
      if (const std::uint64_t length = std::uint64_t{file.records} * file.record_length; length != 0) {
        f.size = std::min<std::uint64_t>(f.size, length); // as it is read
      }
      f.where = i;
      out.push_back(std::move(f));
    }
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    const ExelDosFile& f = files_.at(static_cast<std::size_t>(file.where));
    if (f.pieces.empty() && f.records != 0) {
      return {{}, {}, "its place on the disk is damaged"};
    }
    return {devices::exeldos_read(disk_, f), {}, {}};
  }

  [[nodiscard]] bool can_check() const override { return true; }
  void check(Faults& faults) const override {
    BlockUse use(units(), "unit");
    for (std::size_t i = 0; i < files_.size(); ++i) {
      const std::string name = text(files_[i].name);
      use.claim(files_[i].descriptor, name);
      for (const ExelDosFile::Piece& piece : files_[i].pieces) {
        for (std::size_t unit = piece.unit; unit < piece.unit + piece.units; ++unit) {
          use.claim(unit, name);
        }
      }
    }
    use.note_shared(faults, false);
  }

  [[nodiscard]] bool can_change() const override { return true; }

  std::string add(EditSource& disk, const FileEntry* /*folder*/, const NewFile& file) const override {
    const auto name = new_name(file.name);
    const std::uint64_t size = file.bytes.size();
    std::uint64_t records = 0, record_length = 0;
    if (!record_size(size, records, record_length)) {
      throw std::runtime_error("it is too large for the file records ExelDOS can hold");
    }

    const std::size_t needed = static_cast<std::size_t>((size + ExelDos::kUnit - 1) / ExelDos::kUnit);
    std::vector<bool> allocated(units());
    for (std::size_t unit = 0; unit < units(); ++unit) {
      allocated[unit] = devices::exeldos_unit_taken(disk_, unit);
    }

    std::optional<std::size_t> descriptor;
    for (std::size_t unit = 2; unit < allocated.size(); ++unit) {
      if (!allocated[unit]) {
        descriptor = unit;
        allocated[unit] = true;
        break;
      }
    }
    if (!descriptor) {
      throw std::runtime_error("the disk holds no room for another file");
    }

    std::vector<ExelDosFile::Piece> pieces;
    std::size_t left = needed;
    for (std::size_t unit = 2; unit < allocated.size() && left != 0;) {
      if (allocated[unit]) {
        ++unit;
        continue;
      }
      std::size_t count = 0;
      while (unit + count < allocated.size() && count < 255 && left != 0 && !allocated[unit + count]) {
        ++count;
        --left;
      }
      pieces.push_back({unit, count});
      for (std::size_t n = unit; n < unit + count; ++n) {
        allocated[n] = true;
      }
      unit += count;
    }
    if (left != 0) {
      throw std::runtime_error("there isn't enough room on the disk");
    }

    constexpr std::size_t kMostPieces = (ExelDos::kUnit - 13 - 3) / 3; // (a 0 ends them)
    if (pieces.size() > kMostPieces) {
      throw std::runtime_error("the disk's free space is in too many pieces for the file");
    }

    const auto catalogue = catalogue_slot();
    if (!catalogue) {
      throw std::runtime_error("the disk's directory is full");
    }
    std::optional<std::size_t> catalogue_unit = catalogue->unit;
    if (catalogue_unit == 0) {
      catalogue_unit = free_unit(allocated);
      if (!catalogue_unit) {
        throw std::runtime_error("the disk holds no room for another directory unit");
      }
      allocated[*catalogue_unit] = true;
    }

    std::array<std::uint8_t, ExelDos::kUnit> descriptor_bytes{};
    descriptor_bytes[0] = 0xFD;
    put_be16(descriptor_bytes, 2, records);
    put_be16(descriptor_bytes, 4, record_length);
    for (std::size_t i = 0; i < pieces.size(); ++i) {
      const std::size_t at = 13 + i * 3;
      put_be16(descriptor_bytes, at, pieces[i].unit);
      descriptor_bytes[at + 2] = static_cast<std::uint8_t>(pieces[i].units);
    }

    auto map = source_->bytes(0, ExelDos::kUnit);
    for (std::size_t unit = 0; unit < units(); ++unit) {
      if (allocated[unit] && !devices::exeldos_unit_taken(disk_, unit)) {
        map[16 + unit / 8] = static_cast<std::uint8_t>(map[16 + unit / 8] | (1u << static_cast<unsigned>(unit % 8)));
      }
    }
    disk.write(*source_, 0, map);
    disk.write(*source_, *descriptor * ExelDos::kUnit, descriptor_bytes);

    std::size_t from = 0;
    for (const ExelDosFile::Piece& piece : pieces) {
      std::vector<std::uint8_t> bytes(piece.units * ExelDos::kUnit);
      const std::size_t count = std::min<std::size_t>(bytes.size(), file.bytes.size() - from);
      std::ranges::copy_n(file.bytes.begin() + static_cast<std::ptrdiff_t>(from), count, bytes.begin());
      disk.write(*source_, piece.unit * ExelDos::kUnit, bytes);
      from += count;
    }

    if (catalogue_unit != catalogue->unit) {
      std::vector<std::uint8_t> extra(ExelDos::kUnit);
      extra[0] = 0xD0;
      extra[1] = 0x0D;
      auto tail = catalogue_units();
      std::vector<std::uint8_t> old = source_->bytes(tail * ExelDos::kUnit, ExelDos::kUnit);
      put_be16(old, 510, *catalogue_unit);
      disk.write(*source_, tail * ExelDos::kUnit, old);
      disk.write(*source_, *catalogue_unit * ExelDos::kUnit, extra);
    }

    auto entries = disk.bytes(*catalogue_unit * ExelDos::kUnit, ExelDos::kUnit);
    const std::size_t at = 2 + catalogue->slot * 18;
    std::ranges::fill(entries.begin() + static_cast<std::ptrdiff_t>(at),
                      entries.begin() + static_cast<std::ptrdiff_t>(at + 18), std::uint8_t{0});
    put_name(entries, at, name);
    put_be16(entries, at + 16, *descriptor);
    disk.write(*source_, *catalogue_unit * ExelDos::kUnit, entries);
    return name.name;
  }

  void remove(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file) const override {
    const ExelDosFile& old = files_.at(static_cast<std::size_t>(file.where));
    const auto slot = find_slot(old.descriptor);
    if (!slot) {
      throw std::runtime_error("the file's catalogue entry is damaged, so deleting it isn't safe");
    }
    auto map = source_->bytes(0, ExelDos::kUnit);
    clear_unit(map, old.descriptor);
    for (const ExelDosFile::Piece& piece : old.pieces) {
      for (std::size_t unit = piece.unit; unit < piece.unit + piece.units; ++unit) {
        clear_unit(map, unit);
      }
    }
    disk.write(*source_, 0, map);
    std::array<std::uint8_t, 18> empty{};
    disk.write(*source_, slot->unit * ExelDos::kUnit + 2 + slot->slot * 18, empty);
  }

  std::string rename(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file,
                     std::string_view wanted) const override {
    const ExelDosFile& old = files_.at(static_cast<std::size_t>(file.where));
    const auto name = new_name(wanted, file.name);
    const auto slot = find_slot(old.descriptor);
    if (!slot) {
      throw std::runtime_error("the file's catalogue entry is damaged, so renaming it isn't safe");
    }
    auto entries = source_->bytes(slot->unit * ExelDos::kUnit, ExelDos::kUnit);
    const std::size_t at = 2 + slot->slot * 18;
    put_name(entries, at, name);
    disk.write(*source_, slot->unit * ExelDos::kUnit, entries);
    return name.name;
  }

private:
  [[nodiscard]] std::size_t units() const { return disk_.size() / ExelDos::kUnit; }
  [[nodiscard]] static std::string text(std::string_view name) {
    std::string out;
    for (const char c : name) {
      out += c >= 0x20 && c < 0x7F ? std::string(1, c) : std::format("{{{:02X}}}", static_cast<std::uint8_t>(c));
    }
    return out;
  }

  struct Name {
    std::string name;
    std::string stem;
    std::string extension;
  };
  struct Slot {
    std::size_t unit = 0;
    std::size_t slot = 0;
  };

  [[nodiscard]] static bool record_size(std::uint64_t size, std::uint64_t& records, std::uint64_t& length) {
    if (size == 0) {
      records = 0;
      length = 0;
      return true;
    }
    if (size > 65535u * 65535u) {
      return false;
    }
    for (std::uint64_t record_count = 1; record_count <= 65535u; ++record_count) {
      if (size % record_count == 0) {
        const std::uint64_t record_length = size / record_count;
        if (record_length <= 65535u) {
          records = record_count;
          length = record_length;
          return true;
        }
      }
    }
    records = (size + 255) / 256; // no lengths fit: the last record has zeros at its end
    length = 256;
    return records <= 65535u;
  }

  [[nodiscard]] Name new_name(std::string_view wanted, std::string_view but = {}) const {
    const auto dot = wanted.rfind('.');
    std::string stem(dot == std::string_view::npos ? std::string(wanted) : std::string(wanted.substr(0, dot)));
    std::string extension(dot == std::string_view::npos ? std::string{} : std::string(wanted.substr(dot + 1)));
    stem = upper(plain_letters(stem, "/\\:*?\","));
    extension = upper(plain_letters(extension, "/\\:*?\",."));
    if (stem.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    if (stem.size() > 13 || extension.size() > 3) {
      throw std::runtime_error("ExelDOS names have 13 characters and extensions have 3");
    }
    for (const ExelDosFile& old : files_) {
      const std::string old_name = old.extension.empty() ? text(old.name) : text(old.name) + "." + text(old.extension);
      const std::string own = extension.empty() ? stem : stem + "." + extension;
      if (old_name == own && old_name != but) {
        throw std::runtime_error("there is a file called \"" + old_name + "\" on it already");
      }
    }
    return {extension.empty() ? stem : stem + "." + extension, stem, extension};
  }

  static void put_be16(std::span<std::uint8_t> bytes, std::size_t at, std::uint64_t value) {
    bytes[at] = static_cast<std::uint8_t>(value >> 8);
    bytes[at + 1] = static_cast<std::uint8_t>(value);
  }

  static void put_name(std::span<std::uint8_t> entries, std::size_t at, const Name& name) {
    std::array<std::uint8_t, 13> stem{};
    stem.fill(static_cast<std::uint8_t>(' '));
    std::ranges::copy(name.stem, stem.begin());
    std::ranges::copy(stem, entries.begin() + static_cast<std::ptrdiff_t>(at));

    std::array<std::uint8_t, 3> extension{};
    extension.fill(static_cast<std::uint8_t>(' '));
    std::ranges::copy(name.extension, extension.begin());
    std::ranges::copy(extension, entries.begin() + static_cast<std::ptrdiff_t>(at + 13));
  }

  [[nodiscard]] std::optional<Slot> catalogue_slot() const {
    for (std::size_t at = 1; at < units();) {
      const std::vector<std::uint8_t> unit = source_->bytes(at * ExelDos::kUnit, ExelDos::kUnit);
      if (unit[0] != 0xD0 || unit[1] != 0x0D) {
        break;
      }
      for (std::size_t slot = 0; slot < 28; ++slot) {
        const std::size_t first = 2 + slot * 18;
        if (unit[first] < 0x21 || unit[first] > 0x7E) {
          return Slot{at, slot};
        }
      }
      const std::size_t next = static_cast<std::size_t>(unit[510]) << 8 | unit[511];
      if (next == 0 || next >= units()) {
        return Slot{0, 0};
      }
      at = next;
    }
    return Slot{1, 0};
  }

  [[nodiscard]] std::size_t catalogue_units() const {
    std::size_t tail = 1;
    for (;;) {
      const std::vector<std::uint8_t> unit = source_->bytes(tail * ExelDos::kUnit, ExelDos::kUnit);
      const std::size_t next = static_cast<std::size_t>(unit[510]) << 8 | unit[511];
      if (next == 0 || next >= units()) {
        return tail;
      }
      tail = next;
    }
  }

  [[nodiscard]] std::optional<Slot> find_slot(std::size_t descriptor) const {
    for (std::size_t at = 1; at < units();) {
      const std::vector<std::uint8_t> unit = source_->bytes(at * ExelDos::kUnit, ExelDos::kUnit);
      if (unit[0] != 0xD0 || unit[1] != 0x0D) {
        break;
      }
      for (std::size_t slot = 0; slot < 28; ++slot) {
        const std::size_t entry = 2 + slot * 18;
        const std::size_t own = static_cast<std::size_t>(unit[entry + 16]) << 8 | unit[entry + 17];
        if (unit[entry] >= 0x21 && unit[entry] <= 0x7E && own == descriptor) {
          return Slot{at, slot};
        }
      }
      const std::size_t next = static_cast<std::size_t>(unit[510]) << 8 | unit[511];
      if (next == 0 || next >= units()) {
        break;
      }
      at = next;
    }
    return std::nullopt;
  }

  [[nodiscard]] static std::optional<std::size_t> free_unit(const std::vector<bool>& allocated) {
    for (std::size_t unit = 2; unit < allocated.size(); ++unit) {
      if (!allocated[unit]) {
        return unit;
      }
    }
    return std::nullopt;
  }

  static void clear_unit(std::span<std::uint8_t> map, std::size_t unit) {
    map[16 + unit / 8] = static_cast<std::uint8_t>(map[16 + unit / 8] & ~(1u << static_cast<unsigned>(unit % 8)));
  }

  std::shared_ptr<const Source> source_;
  std::vector<std::uint8_t> disk_;
  std::vector<ExelDosFile> files_;
};

} // namespace

std::unique_ptr<FilingSystem> open_exeldos(std::shared_ptr<const Source> source) {
  if (!devices::is_exeldos_disk(source->bytes(0, 2 * ExelDos::kUnit), source->size())) {
    return nullptr;
  }
  return std::make_unique<ExelDosFiles>(source);
}

} // namespace vitrine::media

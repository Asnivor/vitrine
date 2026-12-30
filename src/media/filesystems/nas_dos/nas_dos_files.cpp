// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/nas_dos/nas_dos.h"
#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <format>

// NAS-DOS, the Nascom 2's (devices/storage/floppy/formats/nas_dos). A file's length is known only to the sector.

namespace vitrine::media {
namespace {

using devices::NasDos;

constexpr std::size_t kEntry = 16;

class NasDosFiles : public FilingSystem {
public:
  explicit NasDosFiles(std::shared_ptr<const Source> source)
      : source_(std::move(source)), track_(source_->bytes(0, NasDos::kDirectoryEnd)) {}

  [[nodiscard]] bool plausible() const { return devices::is_nas_dos_disk(track_, source_->size()); }
  [[nodiscard]] std::string name() const override { return "NAS-DOS"; }
  [[nodiscard]] std::string label() const override { return text(std::span(track_).subspan(NasDos::kName, 8)); }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    std::vector<bool> used(NasDos::kSectors);
    std::fill_n(used.begin(), NasDos::kTrackSectors, true);
    for (const auto& file : list()) {
      const auto first = static_cast<std::size_t>(file.where);
      std::fill_n(used.begin() + static_cast<std::ptrdiff_t>(first), file.size / NasDos::kSector, true);
    }
    return static_cast<std::uint64_t>(std::ranges::count(used, false)) * NasDos::kSector;
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/ = nullptr) const override {
    std::vector<FileEntry> out;
    for (std::size_t at = NasDos::kDirectory; at + kEntry <= track_.size() && track_[at] != 0xFF; at += kEntry) {
      const auto file = devices::nas_dos_file(std::span(track_).subspan(at).first<kEntry>());
      if (!file) {
        continue;
      }
      FileEntry f;
      f.name = text(file->name);
      f.kind = std::format("start &{:04X}, load &{:04X}", file->starts_at, file->loads_at);
      f.where = file->first_sector;
      f.size = file->sectors * NasDos::kSector;
      out.push_back(std::move(f));
    }
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    if (file.size == 0) {
      return {{}, {}, "its place on the disk is damaged"};
    }
    return read_run(*source_, file.where * NasDos::kSector, file.size);
  }

  [[nodiscard]] bool can_check() const override { return true; }
  void check(Faults& faults) const override {
    BlockUse use(NasDos::kSectors, "sector");
    for (const auto& file : list()) {
      for (std::uint64_t sector = 0; sector < file.size / NasDos::kSector; ++sector) {
        use.claim(static_cast<std::size_t>(file.where + sector), file.name);
      }
    }
    use.note_shared(faults, false);
  }

private:
  [[nodiscard]] static std::string text(std::span<const std::uint8_t> name) {
    std::string out;
    for (const auto c : name) {
      out += c >= 0x20 && c < 0x7F ? std::string(1, static_cast<char>(c)) : std::format("{{{:02X}}}", c);
    }
    out.erase(out.find_last_not_of(' ') + 1);
    return out;
  }

  std::shared_ptr<const Source> source_;
  std::vector<std::uint8_t> track_;
};

} // namespace

std::unique_ptr<FilingSystem> open_nas_dos(std::shared_ptr<const Source> source) {
  if (source->size() != NasDos::kSide) { // one side: the other is a disk of its own
    return nullptr;
  }
  auto files = std::make_unique<NasDosFiles>(std::move(source));
  return files->plausible() ? std::move(files) : nullptr;
}

} // namespace vitrine::media

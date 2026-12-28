// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/luxor/abc_dos.h"
#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <span>
#include <utility>

// The disks of the Luxor ABC 80 and ABC 800, in ABC-DOS and UFD-DOS. The directory and the files' lists of parts are
// read in devices/storage/floppy/formats/luxor (its README has the layout); here are their names and contents. A file's
// length is known in whole sectors only.

namespace vitrine::media {
namespace {

constexpr std::size_t kDataBytes = devices::kAbcSectorBytes - devices::kAbcSectorHeader;
constexpr std::size_t kLetters = 8;

// The machine's letters, which have the Swedish ones where ASCII has brackets.
std::string letter(char c) {
  static constexpr std::array<std::pair<char, std::string_view>, 11> kSwedish{{{'$', "¤"},
                                                                               {'@', "É"},
                                                                               {'[', "Ä"},
                                                                               {'\\', "Ö"},
                                                                               {']', "Å"},
                                                                               {'^', "Ü"},
                                                                               {'`', "é"},
                                                                               {'{', "ä"},
                                                                               {'|', "ö"},
                                                                               {'}', "å"},
                                                                               {'~', "ü"}}};
  const auto found = std::ranges::find(kSwedish, c, &std::pair<char, std::string_view>::first);
  return found != kSwedish.end() ? std::string(found->second) : std::string(1, c);
}

std::string words(std::span<const char> letters) {
  std::string out;
  for (const char c : letters) {
    out += letter(c);
  }
  out.erase(out.find_last_not_of(' ') + 1);
  return out;
}

class AbcDos : public FilingSystem {
public:
  AbcDos(std::shared_ptr<const Source> source, devices::AbcSectorOrder order, std::vector<devices::AbcDosFile> files)
      : source_(std::move(source)), order_(order), files_(std::move(files)) {}

  [[nodiscard]] std::string name() const override { return "Luxor ABC-DOS"; }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/) const override {
    std::vector<FileEntry> out;
    for (std::size_t index = 0; index < files_.size(); ++index) {
      const std::span<const char> letters(files_[index].name);
      FileEntry entry;
      entry.name = words(letters.first(kLetters));
      const std::string extension = words(letters.subspan(kLetters));
      if (!extension.empty()) {
        entry.name += "." + extension;
      }
      entry.size = files_[index].sectors.size() * kDataBytes;
      entry.where = index;
      out.push_back(std::move(entry));
    }
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    FileData data;
    if (file.where >= files_.size()) {
      data.problem = "it isn't on the disk";
      return data;
    }
    const devices::AbcDosFile& found = files_[static_cast<std::size_t>(file.where)];
    for (const std::size_t sector : found.sectors) {
      std::array<std::uint8_t, devices::kAbcSectorBytes> bytes{};
      const auto offset = devices::abc_dos_offset(static_cast<std::size_t>(source_->size()), order_, sector);
      if (!offset || !source_->read(*offset, bytes)) {
        data.bad.push_back({data.bytes.size(), kDataBytes});
      }
      data.bytes.insert(data.bytes.end(), bytes.begin() + static_cast<std::ptrdiff_t>(devices::kAbcSectorHeader),
                        bytes.end());
    }
    // the directory counts the sector with the list of the file's parts too
    if (found.recorded_sectors > found.sectors.size() + 1) {
      data.problem =
          std::format("only {} of its {} sectors are its own", found.sectors.size(), found.recorded_sectors - 1);
    }
    return data;
  }

  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    BlockUse use(source_->size() / devices::kAbcSectorBytes, "sector");
    for (const FileEntry& file : list(nullptr)) {
      for (const std::size_t sector : files_[static_cast<std::size_t>(file.where)].sectors) {
        (void)use.claim(sector, file.name);
      }
    }
    use.note_shared(faults, false);
  }

private:
  std::shared_ptr<const Source> source_;
  devices::AbcSectorOrder order_;
  std::vector<devices::AbcDosFile> files_;
};

} // namespace

std::unique_ptr<FilingSystem> open_abc_dos(std::shared_ptr<const Source> source) {
  constexpr std::uint64_t kLargest = 1'025'024;
  if (source->size() > kLargest ||
      !devices::abc_dos_offset(static_cast<std::size_t>(source->size()), devices::AbcSectorOrder{}, 0)) {
    return nullptr;
  }
  const auto image = source->bytes(0, static_cast<std::size_t>(source->size()));
  const auto order = devices::abc_sector_order(image);
  return order ? std::make_unique<AbcDos>(std::move(source), *order, devices::abc_dos_files(image, *order)) : nullptr;
}

} // namespace vitrine::media

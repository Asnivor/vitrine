// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/exeldos/exeldos.h"
#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <format>

// ExelDOS, of the EXL 100's Exeldisk (devices/storage/floppy/formats/exeldos). A file's length is known to the unit of 512
// bytes, or by its records.

namespace vitrine::media {
namespace {

using devices::ExelDos;
using devices::ExelDosFile;

class ExelDosFiles : public FilingSystem {
public:
  explicit ExelDosFiles(const Source& source)
      : disk_(source.bytes(0, static_cast<std::size_t>(source.size()))), files_(devices::exeldos_files(disk_)) {}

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

private:
  [[nodiscard]] std::size_t units() const { return disk_.size() / ExelDos::kUnit; }
  [[nodiscard]] static std::string text(std::string_view name) {
    std::string out;
    for (const char c : name) {
      out += c >= 0x20 && c < 0x7F ? std::string(1, c) : std::format("{{{:02X}}}", static_cast<std::uint8_t>(c));
    }
    return out;
  }

  std::vector<std::uint8_t> disk_;
  std::vector<ExelDosFile> files_;
};

} // namespace

std::unique_ptr<FilingSystem> open_exeldos(std::shared_ptr<const Source> source) {
  if (!devices::is_exeldos_disk(source->bytes(0, 2 * ExelDos::kUnit), source->size())) {
    return nullptr;
  }
  return std::make_unique<ExelDosFiles>(*source);
}

} // namespace vitrine::media

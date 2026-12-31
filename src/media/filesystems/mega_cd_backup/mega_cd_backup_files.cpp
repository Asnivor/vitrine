// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/memory_card/mega_cd/mega_cd_backup.h"
#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <stdexcept>

// The Mega-CD's backup RAM, its own or the cartridge's (devices/storage/memory_card/mega_cd). A save is only its name
// and its data, so a file of it is the data.

namespace vitrine::media {
namespace {

using devices::MegaCdSave;

constexpr std::string_view kGuarded = "Mega-CD save, guarded", kPlain = "Mega-CD save";

class MegaCdBackupFiles : public FilingSystem {
public:
  explicit MegaCdBackupFiles(std::shared_ptr<const Source> source)
      : source_(std::move(source)), memory_(source_->bytes(0, source_->size())),
        saves_(devices::mega_cd_saves(memory_)) {}

  [[nodiscard]] std::string name() const override { return "Mega-CD backup RAM"; }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    return devices::mega_cd_free_bytes(memory_);
  }
  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/ = nullptr) const override {
    std::vector<FileEntry> out;
    for (std::size_t i = 0; i < saves_.size(); ++i) {
      FileEntry f;
      f.name = shown(saves_[i].name);
      f.kind = saves_[i].guarded ? kGuarded : kPlain;
      f.size = saves_[i].data.size();
      f.where = i;
      out.push_back(std::move(f));
    }
    return out;
  }
  [[nodiscard]] FileData read(const FileEntry& file) const override {
    const MegaCdSave& save = saves_.at(static_cast<std::size_t>(file.where));
    return {save.data, {}, save.problem};
  }

  [[nodiscard]] bool can_change() const override { return true; }
  std::string add(EditSource& disk, const FileEntry* /*folder*/, const NewFile& file) const override {
    const std::string name = stored_name(split_name(file.name).first, nullptr);
    if (file.bytes.empty()) {
      throw std::runtime_error("\"" + file.name + "\" is empty");
    }
    auto saves = saves_;
    saves.push_back({name, file.kind == kGuarded, file.bytes, {}});
    put(disk, saves);
    return shown(name);
  }
  void remove(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file) const override {
    auto saves = saves_;
    saves.erase(saves.begin() + static_cast<std::ptrdiff_t>(file.where));
    put(disk, saves);
  }
  std::string rename(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file,
                     std::string_view name) const override {
    auto saves = saves_;
    MegaCdSave& save = saves.at(static_cast<std::size_t>(file.where));
    save.name = stored_name(name, &saves_.at(static_cast<std::size_t>(file.where)));
    put(disk, saves);
    return shown(save.name);
  }

  [[nodiscard]] bool can_check() const override { return true; }
  void check(Faults& faults) const override {
    for (const MegaCdSave& save : saves_) {
      if (!save.problem.empty()) {
        (void)faults.add(shown(save.name), save.problem);
      }
    }
  }

private:
  // Without the signs that fill a name up.
  [[nodiscard]] static std::string shown(std::string_view name) {
    const auto end = name.find_last_not_of("_ ");
    std::string out(name.substr(0, end == std::string_view::npos ? 1 : end + 1));
    std::ranges::replace_if(out, [](char c) { return c < ' ' || c > '~'; }, '?');
    return out;
  }
  // Throws for one that another save has.
  [[nodiscard]] std::string stored_name(std::string_view name, const MegaCdSave* own) const {
    if (name.empty() || name.size() > devices::kMegaCdNameLength) {
      throw std::runtime_error("a save's name has up to 11 letters and digits");
    }
    std::string stored = devices::mega_cd_name(name);
    for (const MegaCdSave& save : saves_) {
      if (&save != own && save.name == stored) {
        throw std::runtime_error("there is a save called \"" + shown(stored) + "\" already");
      }
    }
    return stored;
  }
  void put(EditSource& disk, std::span<const MegaCdSave> saves) const {
    for (const MegaCdSave& save : saves) {
      if (!save.problem.empty()) { // they are all written anew
        throw std::runtime_error("\"" + shown(save.name) + "\" is damaged: " + save.problem);
      }
    }
    const auto memory = devices::mega_cd_backup_with(memory_, saves);
    if (!memory) {
      throw std::runtime_error("there isn't enough room for it");
    }
    disk.write(*source_, 0, *memory);
  }

  std::shared_ptr<const Source> source_;
  std::vector<std::uint8_t> memory_;
  std::vector<MegaCdSave> saves_;
};

} // namespace

std::unique_ptr<FilingSystem> open_mega_cd_backup(std::shared_ptr<const Source> source) {
  constexpr std::uint64_t kMost = 0x80000, kEnd = 64;
  if (source->size() < devices::kMegaCdMemory || source->size() > kMost ||
      source->size() % devices::kMegaCdMemory != 0 ||
      !devices::is_mega_cd_backup(source->bytes(source->size() - kEnd, kEnd))) {
    return nullptr;
  }
  return std::make_unique<MegaCdBackupFiles>(std::move(source));
}

} // namespace vitrine::media

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/memory_card/saturn/saturn_backup.h"
#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <format>
#include <stdexcept>

// A Saturn's backup memory (devices/storage/memory_card/saturn). Its saves are listed as .bup files, which keep the
// comment, the language and the date.

namespace vitrine::media {
namespace {

using devices::SaturnSave;

constexpr std::string_view kExtension = ".bup";

class SaturnBackupFiles : public FilingSystem {
public:
  SaturnBackupFiles(std::shared_ptr<const Source> source, std::vector<std::uint8_t> memory, std::size_t block)
      : source_(std::move(source)), memory_(std::move(memory)), block_(block), saves_(devices::saturn_saves(memory_)) {}

  [[nodiscard]] std::string name() const override { return "Saturn backup memory"; }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override { return devices::saturn_free_bytes(memory_); }
  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/ = nullptr) const override {
    std::vector<FileEntry> out;
    for (std::size_t i = 0; i < saves_.size(); ++i) {
      FileEntry f;
      f.name = text(saves_[i].name) + std::string(kExtension);
      f.kind = "Saturn save";
      f.comment = text(saves_[i].comment);
      f.date = devices::saturn_date(saves_[i].date);
      f.size = devices::saturn_bup_of(saves_[i]).size();
      f.where = i;
      out.push_back(std::move(f));
    }
    return out;
  }
  [[nodiscard]] FileData read(const FileEntry& file) const override {
    const SaturnSave& save = saves_.at(static_cast<std::size_t>(file.where));
    return {devices::saturn_bup_of(save), {}, save.problem};
  }

  [[nodiscard]] bool can_change() const override { return true; }
  [[nodiscard]] std::size_t entry_bytes() const override { return devices::kSaturnBupHeader; }
  std::string add(EditSource& disk, const FileEntry* /*folder*/, const NewFile& file) const override {
    auto save = devices::saturn_bup(file.bytes);
    if (!save) {
      throw std::runtime_error("\"" + file.name + "\" is no Saturn save: those are .bup files");
    }
    save->name = stored_name(save->name, nullptr);
    auto memory = memory_;
    if (!devices::add_saturn_save(memory, *save)) {
      throw std::runtime_error(std::format("it has {} bytes, and there is room for {}", save->data.size(),
                                           devices::saturn_free_bytes(memory_)));
    }
    put(disk, memory);
    return text(save->name) + std::string(kExtension);
  }
  void remove(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file) const override {
    auto memory = memory_;
    devices::delete_saturn_save(memory, saves_.at(static_cast<std::size_t>(file.where)));
    put(disk, memory);
  }
  std::string rename(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file,
                     std::string_view name) const override {
    const SaturnSave& save = saves_.at(static_cast<std::size_t>(file.where));
    if (name.ends_with(kExtension)) {
      name.remove_suffix(kExtension.size());
    }
    const std::string stored = stored_name(name, &save);
    auto memory = memory_;
    devices::rename_saturn_save(memory, save, stored);
    put(disk, memory);
    return text(stored) + std::string(kExtension);
  }

  [[nodiscard]] bool can_check() const override { return true; }
  void check(Faults& faults) const override {
    BlockUse use(memory_.size() / block_, "block");
    use.reserve(0);
    use.reserve(1);
    for (const SaturnSave& save : saves_) {
      for (const auto block : save.blocks) {
        (void)use.claim(block, text(save.name));
      }
      if (!save.problem.empty()) {
        (void)faults.add(text(save.name), save.problem);
      }
    }
    use.note_shared(faults, false);
  }

private:
  [[nodiscard]] static std::string text(std::string_view name) {
    std::string out;
    for (const char c : name) {
      const auto byte = static_cast<std::uint8_t>(c);
      if (byte >= 0x20 && byte < 0x7F) {
        out += c;
      } else if (byte > 0xA0 && byte < 0xE0) { // a kana half as wide as usual: U+FF61 and on
        const unsigned code = 0xFF61 + byte - 0xA1;
        out += {static_cast<char>(0xE0 | code >> 12), static_cast<char>(0x80 | (code >> 6 & 0x3F)),
                static_cast<char>(0x80 | (code & 0x3F))};
      } else {
        out += std::format("{{{:02X}}}", byte);
      }
    }
    return out;
  }
  // Throws for one that can't be, or that another save has.
  [[nodiscard]] std::string stored_name(std::string_view name, const SaturnSave* own) const {
    if (name.empty() || name.size() > devices::kSaturnNameLength ||
        !std::ranges::all_of(name, [](char c) { return c >= ' ' && c < 0x7F; })) {
      throw std::runtime_error("a save's name has up to 11 letters, digits and signs");
    }
    for (const SaturnSave& save : saves_) {
      if (&save != own && save.name == name) {
        throw std::runtime_error("there is a save called \"" + text(name) + "\" already");
      }
    }
    return std::string(name);
  }
  void put(EditSource& disk, const std::vector<std::uint8_t>& memory) const {
    for (std::size_t at = 0; at < memory.size(); at += block_) {
      const auto block = std::span(memory).subspan(at, block_);
      if (!std::ranges::equal(block, std::span(memory_).subspan(at, block_))) {
        disk.write(*source_, at, block);
      }
    }
  }

  std::shared_ptr<const Source> source_;
  std::vector<std::uint8_t> memory_;
  std::size_t block_;
  std::vector<SaturnSave> saves_;
};

} // namespace

std::unique_ptr<FilingSystem> open_saturn_backup(std::shared_ptr<const Source> source) {
  constexpr std::uint64_t kMost = 0x1000000;
  if (source->size() < devices::kSaturnMemory || source->size() > kMost ||
      !devices::is_saturn_backup(source->bytes(0, 0x800))) {
    return nullptr;
  }
  auto memory = source->bytes(0, source->size());
  const auto parts = devices::saturn_backups(memory);
  if (parts.size() != 1 || parts.front().spaced) {
    return nullptr;
  }
  return std::make_unique<SaturnBackupFiles>(std::move(source), std::move(memory), parts.front().block);
}

} // namespace vitrine::media

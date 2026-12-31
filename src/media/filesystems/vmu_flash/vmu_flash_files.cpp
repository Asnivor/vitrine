// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/memory_card/vmu/vmu_flash.h"
#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <format>
#include <stdexcept>

// The flash memory of a Dreamcast's Visual Memory (devices/storage/memory_card/vmu). Its files are listed as .dci
// files, which keep the name and the date.

namespace vitrine::media {
namespace {

using devices::VmuSave;

constexpr std::string_view kExtension = ".dci";

class VmuFlashFiles : public FilingSystem {
public:
  explicit VmuFlashFiles(std::shared_ptr<const Source> source)
      : source_(std::move(source)), flash_(source_->bytes(0, devices::kVmuFlashSize)),
        saves_(devices::vmu_saves(flash_)) {}

  [[nodiscard]] std::string name() const override { return "Visual Memory"; }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    return devices::vmu_free_blocks(flash_) * devices::kVmuBlock;
  }
  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/ = nullptr) const override {
    std::vector<FileEntry> out;
    for (std::size_t i = 0; i < saves_.size(); ++i) {
      FileEntry f;
      f.name = text(saves_[i].name()) + std::string(kExtension);
      f.kind = saves_[i].game() ? "Visual Memory game" : "Dreamcast save";
      f.comment = devices::vmu_save_title(saves_[i]);
      f.date = saves_[i].date();
      f.size = saves_[i].entry.size() + saves_[i].data.size();
      f.where = i;
      out.push_back(std::move(f));
    }
    return out;
  }
  [[nodiscard]] FileData read(const FileEntry& file) const override {
    const VmuSave& save = saves_.at(static_cast<std::size_t>(file.where));
    return {devices::vmu_dci_of(save), {}, save.problem};
  }

  [[nodiscard]] bool can_change() const override { return true; }
  [[nodiscard]] std::size_t entry_bytes() const override { return VmuSave{}.entry.size(); }
  [[nodiscard]] NewFile as_stored(NewFile file) const override {
    if (const auto save = devices::vmu_loose_save(file.bytes, split_name(file.name).first)) {
      file.bytes = devices::vmu_dci_of(*save);
    }
    return file;
  }
  std::string add(EditSource& disk, const FileEntry* /*folder*/, const NewFile& file) const override {
    const auto save = devices::vmu_loose_save(file.bytes, split_name(file.name).first);
    if (!save) {
      throw std::runtime_error("\"" + file.name + "\" is no Visual Memory file: those are .dci and .vms files");
    }
    must_be_new(save->name(), nullptr);
    auto flash = flash_;
    if (!devices::add_vmu_save(flash, *save)) {
      const std::size_t blocks = save->data.size() / devices::kVmuBlock;
      throw std::runtime_error(
          save->game() ? std::format("a game needs the first {} blocks, and they aren't free", blocks)
                       : std::format("it needs {} blocks, and {} are free", blocks, devices::vmu_free_blocks(flash_)));
    }
    put(disk, flash);
    return text(save->name()) + std::string(kExtension);
  }
  void remove(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file) const override {
    auto flash = flash_;
    devices::delete_vmu_save(flash, saves_.at(static_cast<std::size_t>(file.where)));
    put(disk, flash);
  }
  std::string rename(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file,
                     std::string_view name) const override {
    const VmuSave& save = saves_.at(static_cast<std::size_t>(file.where));
    if (name.ends_with(kExtension)) {
      name.remove_suffix(kExtension.size());
    }
    if (name.empty() || name.size() > devices::kVmuNameLength) {
      throw std::runtime_error("a name has up to 12 letters, digits, '.' and '_'");
    }
    auto flash = flash_;
    devices::rename_vmu_save(flash, save, name);
    const std::string stored = devices::vmu_saves(flash).at(static_cast<std::size_t>(file.where)).name();
    must_be_new(stored, &save);
    put(disk, flash);
    return text(stored) + std::string(kExtension);
  }

  [[nodiscard]] bool can_check() const override { return true; }
  void check(Faults& faults) const override {
    BlockUse use(devices::kVmuFlashSize / devices::kVmuBlock, "block");
    for (const VmuSave& save : saves_) {
      for (const auto block : save.blocks) {
        (void)use.claim(block, text(save.name()));
      }
      if (!save.problem.empty()) {
        (void)faults.add(text(save.name()), save.problem);
      }
    }
    use.note_shared(faults, false);
  }

private:
  [[nodiscard]] static std::string text(std::string_view name) {
    std::string out;
    for (const char c : name) {
      out += c >= 0x20 && c < 0x7F ? std::string(1, c) : std::format("{{{:02X}}}", static_cast<std::uint8_t>(c));
    }
    return out;
  }
  void must_be_new(std::string_view name, const VmuSave* own) const {
    for (const VmuSave& save : saves_) {
      if (&save != own && save.name() == name) {
        throw std::runtime_error("there is a file called \"" + text(name) + "\" already");
      }
    }
  }
  void put(EditSource& disk, const std::vector<std::uint8_t>& flash) const {
    for (std::size_t at = 0; at < flash.size(); at += devices::kVmuBlock) {
      const auto block = std::span(flash).subspan(at, devices::kVmuBlock);
      if (!std::ranges::equal(block, std::span(flash_).subspan(at, devices::kVmuBlock))) {
        disk.write(*source_, at, block);
      }
    }
  }

  std::shared_ptr<const Source> source_;
  std::vector<std::uint8_t> flash_;
  std::vector<VmuSave> saves_;
};

} // namespace

std::unique_ptr<FilingSystem> open_vmu_flash(std::shared_ptr<const Source> source) {
  if (source->size() != devices::kVmuFlashSize ||
      devices::vmu_file(source->bytes(0, devices::kVmuFlashSize), source->size()) != devices::VmuFile::Flash) {
    return nullptr;
  }
  return std::make_unique<VmuFlashFiles>(std::move(source));
}

} // namespace vitrine::media

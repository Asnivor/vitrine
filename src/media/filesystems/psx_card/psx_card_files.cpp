// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/memory_card/psx/psx_card.h"
#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <format>
#include <numeric>
#include <stdexcept>

// A PlayStation's memory card (devices/storage/memory_card/psx): 15 blocks of 8K, with a file of saved games in one or
// more of them.

namespace vitrine::media {
namespace {

using devices::PsxSave;

constexpr std::size_t kFrame = 0x80;
constexpr std::size_t kBlocks = devices::kPsxCardSize / devices::kPsxBlock;

class PsxCardFiles : public FilingSystem {
public:
  explicit PsxCardFiles(std::shared_ptr<const Source> source)
      : source_(std::move(source)), card_(source_->bytes(0, devices::kPsxCardSize)), saves_(devices::psx_saves(card_)) {
  }

  [[nodiscard]] std::string name() const override { return "PlayStation memory card"; }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    return devices::psx_free_blocks(card_) * devices::kPsxBlock;
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/ = nullptr) const override {
    std::vector<FileEntry> out;
    for (std::size_t i = 0; i < saves_.size(); ++i) {
      const auto data = devices::psx_save_data(card_, saves_[i]);
      FileEntry f;
      f.name = text(saves_[i].name);
      f.kind = devices::is_pocketstation_program(data) ? "PocketStation program" : "PlayStation save";
      f.comment = devices::psx_save_title(data);
      f.size = data.size();
      f.where = i;
      out.push_back(std::move(f));
    }
    return out;
  }
  [[nodiscard]] FileData read(const FileEntry& file) const override {
    const PsxSave& save = saves_.at(static_cast<std::size_t>(file.where));
    return {devices::psx_save_data(card_, save), {}, save.problem};
  }

  [[nodiscard]] bool can_change() const override { return true; }
  [[nodiscard]] NewFile as_stored(NewFile file) const override {
    if (auto save = devices::psx_loose_save(file.bytes, file.name)) {
      file.name = std::move(save->name);
      file.bytes = std::move(save->data);
    }
    return file;
  }
  std::string add(EditSource& disk, const FileEntry* /*folder*/, const NewFile& file) const override {
    if (!devices::psx_loose_save(file.bytes, file.name)) {
      throw std::runtime_error("\"" + file.name +
                               "\" is no PlayStation save: those are .mcs, .psx and .psv files, or a "
                               "save by itself");
    }
    const std::string name = stored_name(file.name, nullptr);
    auto card = card_;
    if (!devices::add_psx_save(card, name, file.bytes)) {
      throw std::runtime_error(std::format("it needs {} blocks, and the card has {} free",
                                           file.bytes.size() / devices::kPsxBlock, devices::psx_free_blocks(card_)));
    }
    put(disk, card);
    return text(name);
  }
  void remove(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file) const override {
    auto card = card_;
    devices::delete_psx_save(card, saves_.at(static_cast<std::size_t>(file.where)));
    put(disk, card);
  }
  std::string rename(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file,
                     std::string_view name) const override {
    const PsxSave& save = saves_.at(static_cast<std::size_t>(file.where));
    const std::string stored = stored_name(name, &save);
    auto card = card_;
    devices::rename_psx_save(card, save, stored);
    put(disk, card);
    return text(stored);
  }

  [[nodiscard]] bool can_check() const override { return true; }
  void check(Faults& faults) const override {
    BlockUse use(kBlocks, "block");
    use.reserve(0);
    for (const PsxSave& save : saves_) {
      for (const std::uint8_t block : save.blocks) {
        (void)use.claim(block, text(save.name));
      }
      if (!save.problem.empty()) {
        (void)faults.add(text(save.name), save.problem);
      }
    }
    use.note_shared(faults, false);
    auto card = card_;
    bool changed = false;
    for (std::size_t block = 1; block < kBlocks; ++block) {
      auto* const entry = card.data() + block * kFrame;
      if ((entry[0] & 0xF0) != 0xA0 && !use.taken(block)) {
        if (faults.add("", std::format("block {} is no file's, but isn't free", block), "make it free")) {
          entry[0] = static_cast<std::uint8_t>(0xA0 | (entry[0] & 0x03));
          entry[kFrame - 1] = sum(entry);
          changed = true;
        }
      } else if (entry[kFrame - 1] != sum(entry)) {
        if (faults.add(
                "",
                std::format("the checksum of block {}'s entry is wrong, so the console takes it for damaged", block),
                "work it out again")) {
          entry[kFrame - 1] = sum(entry);
          changed = true;
        }
      }
    }
    if (changed) {
      put(faults.disk(), card);
    }
  }

private:
  [[nodiscard]] static std::uint8_t sum(const std::uint8_t* entry) {
    return std::accumulate(entry, entry + kFrame - 1, std::uint8_t{0},
                           [](std::uint8_t a, std::uint8_t b) { return static_cast<std::uint8_t>(a ^ b); });
  }
  [[nodiscard]] static std::string text(std::string_view name) {
    std::string out;
    for (const char c : name) {
      out += c >= 0x20 && c < 0x7F ? std::string(1, c) : std::format("{{{:02X}}}", static_cast<std::uint8_t>(c));
    }
    return out;
  }
  // Throws for one that the card can't have, or that another file has.
  [[nodiscard]] std::string stored_name(std::string_view name, const PsxSave* own) const {
    if (name.empty() || name.size() > devices::kPsxNameLength ||
        !std::ranges::all_of(name, [](char c) { return c > ' ' && c < 0x7F && c != '?' && c != '*'; })) {
      throw std::runtime_error("a save's name on the card has up to 20 letters, digits and signs, without spaces");
    }
    for (const PsxSave& save : saves_) {
      if (&save != own && save.name == name) {
        throw std::runtime_error("the card has a save called \"" + text(name) + "\" already");
      }
    }
    return std::string(name);
  }
  void put(EditSource& disk, const std::vector<std::uint8_t>& card) const {
    for (std::size_t at = 0; at < card.size(); at += kFrame) {
      const auto frame = std::span(card).subspan(at, kFrame);
      if (!std::ranges::equal(frame, std::span(card_).subspan(at, kFrame))) {
        disk.write(*source_, at, frame);
      }
    }
  }

  std::shared_ptr<const Source> source_;
  std::vector<std::uint8_t> card_;
  std::vector<PsxSave> saves_;
};

} // namespace

std::unique_ptr<FilingSystem> open_psx_card(std::shared_ptr<const Source> source) {
  if (source->size() != devices::kPsxCardSize ||
      devices::psx_card_file(source->bytes(0, 2 * kFrame), source->size()) != devices::PsxCardFile::Card) {
    return nullptr;
  }
  return std::make_unique<PsxCardFiles>(std::move(source));
}

} // namespace vitrine::media

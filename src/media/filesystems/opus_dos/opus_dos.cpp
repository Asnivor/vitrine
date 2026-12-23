// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <format>

// The Opus Discovery's: sectors of 256 bytes, the first about the disk itself, the rest counted from 0 as blocks. The
// directory starts at block 0, with an entry of its own for the room it takes and the disk's name. An entry has the
// bytes used in the file's last block, less one; its first and last block; and its name. The one that starts at the
// disk's last block and ends at FFFF ends the directory. A file SAVEd from BASIC begins with a tape header's numbers.
// Worked out from TOSEC's disks.

namespace vitrine::media {
namespace {

constexpr std::size_t kBlock = 256, kEntry = 16, kHeader = 7;

class OpusDos : public FilingSystem {
public:
  explicit OpusDos(std::shared_ptr<const Source> source) : source_(std::move(source)) {
    const auto first = source_->bytes(kBlock, kEntry);
    const std::uint64_t blocks = le16(first, 4) + std::uint64_t{1};
    if (le16(first, 2) != 0 || blocks > 64 || le16(first, 0) != 0xFF) {
      return;
    }
    directory_ = source_->bytes(kBlock, static_cast<std::size_t>(blocks) * kBlock);
    const auto total = source_->size() / kBlock - 1;
    std::uint64_t before = 0;
    for (std::size_t at = 0; at + kEntry <= directory_.size(); at += kEntry) {
      const auto start = le16(directory_, at + 2), end = le16(directory_, at + 4);
      if (end == 0xFFFF) {
        good_ = start <= total && start >= before;
        entries_ = at / kEntry;
        return;
      }
      // the files are in the disk's order, each after the last
      if (le16(directory_, at) > 0xFF || end < start || end >= total || (at != 0 && start <= before)) {
        return;
      }
      before = end;
      used_ += end - start + std::uint64_t{1};
    }
  }

  [[nodiscard]] bool plausible() const { return good_; }
  [[nodiscard]] std::string name() const override { return "Opus Discovery"; }
  [[nodiscard]] std::string label() const override { return text(0); }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    return (le16(directory_, entries_ * kEntry + 2) -
            std::min<std::uint64_t>(used_, le16(directory_, entries_ * kEntry + 2))) *
           kBlock;
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/) const override {
    std::vector<FileEntry> out;
    for (std::size_t n = 1; n < entries_; ++n) {
      const auto at = n * kEntry;
      const std::uint64_t start = le16(directory_, at + 2), end = le16(directory_, at + 4);
      FileEntry f;
      f.name = text(n);
      f.where = (start + 1) * kBlock;
      f.size = (end - start) * kBlock + le16(directory_, at) + 1;
      if (f.size > kHeader) {
        const auto h = source_->bytes(f.where, kHeader);
        const unsigned length = le16(h, 1), first = le16(h, 3), second = le16(h, 5);
        if (h[0] <= 3 && length + kHeader == f.size) { // else a file a program wrote: text, or its own
          f.where += kHeader;
          f.size = length;
          f.kind = h[0] == 0   ? (second < 10000 ? std::format("BASIC LINE {}", second) : "BASIC")
                   : h[0] == 1 ? "number array"
                   : h[0] == 2 ? "character array"
                               : std::format("CODE {},{}", first, length);
        }
      }
      out.push_back(std::move(f));
    }
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    return read_run(*source_, file.where, file.size);
  }

private:
  [[nodiscard]] std::string text(std::size_t entry) const {
    std::string out;
    for (std::size_t i = 6; i < kEntry; ++i) {
      const auto c = directory_[entry * kEntry + i];
      out += c >= 0x20 && c < 0x7F ? std::string(1, static_cast<char>(c)) : std::format("{{{:02X}}}", c);
    }
    out.erase(out.find_last_not_of(' ') + 1);
    return out;
  }

  std::shared_ptr<const Source> source_;
  std::vector<std::uint8_t> directory_;
  std::size_t entries_ = 0;
  std::uint64_t used_ = 0; // blocks
  bool good_ = false;
};

} // namespace

std::unique_ptr<FilingSystem> open_opus_dos(std::shared_ptr<const Source> source) {
  if (source->size() != 40 * 18 * kBlock && source->size() != 80 * 18 * kBlock && source->size() != 160 * 18 * kBlock) {
    return nullptr;
  }
  auto files = std::make_unique<OpusDos>(std::move(source));
  return files->plausible() ? std::move(files) : nullptr;
}

} // namespace vitrine::media

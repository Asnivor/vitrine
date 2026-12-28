// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <cstdio>
#include <format>
#include <stdexcept>

// The Opus Discovery's: sectors of 256 bytes, the first about the disk itself, the rest counted from 0 as blocks. The
// directory starts at block 0, with an entry of its own for the room it takes and the disk's name. An entry has the
// bytes used in the file's last block, less one; its first and last block; and its name. The one that starts at the
// disk's last block and ends at FFFF ends the directory. A file SAVEd from BASIC begins with a tape header's numbers.
// Worked out from TOSEC's disks.

namespace vitrine::media {
namespace {

constexpr std::size_t kBlock = 256, kEntry = 16, kHeader = 7;
constexpr unsigned kNoLine = 0x8000; // of a BASIC program that doesn't run by itself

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
      f.more = n;
      f.size = (end - start) * kBlock + le16(directory_, at) + 1;
      if (f.size >= kHeader) {
        const auto h = source_->bytes(f.where, kHeader);
        const unsigned length = le16(h, 1), first = le16(h, 3); // where it was, or the line it starts at
        if (h[0] <= 3 && length + kHeader == f.size) { // else a file a program wrote: text, or its own
          f.where += kHeader;
          f.size = length;
          f.kind = h[0] == 0   ? (first < 10000 ? std::format("BASIC LINE {}", first) : "BASIC")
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

  [[nodiscard]] bool can_change() const override { return true; }

  // A file is one piece, and the entries are in the order of their blocks.
  std::string add(EditSource& disk, const FileEntry* /*folder*/, const NewFile& file) const override {
    constexpr std::size_t kMostBytes = 65535;
    const auto name = new_name(file.name, {});
    if (file.bytes.size() > kMostBytes) {
      throw std::runtime_error("it is too large for a file of this machine's");
    }
    if ((entries_ + 2) * kEntry > directory_.size()) {
      throw std::runtime_error("the disk's directory is full");
    }
    std::vector<std::uint8_t> data(kHeader);
    unsigned first = 0x8000, line = kNoLine;
    const bool basic = file.kind.starts_with("BASIC");
    if (basic) {
      (void)std::sscanf(file.kind.c_str(), "BASIC LINE %u", &line);
    } else {
      (void)std::sscanf(file.kind.c_str(), "CODE %u", &first);
    }
    data[0] = basic ? 0 : 3;
    put_le16(data, 1, file.bytes.size());
    put_le16(data, 3, basic ? line : first);
    put_le16(data, 5, basic ? file.bytes.size() : kNoLine); // a program's length without its variables
    data.insert(data.end(), file.bytes.begin(), file.bytes.end());
    const auto last = data.size() - 1, blocks = last / kBlock + 1;
    data.resize(blocks * kBlock);

    std::size_t n = 1;
    std::uint64_t start = le16(directory_, 4) + std::uint64_t{1};
    while (n <= entries_ && le16(directory_, n * kEntry + 2) < start + blocks) { // the last one's is the disk's end
      start = le16(directory_, n++ * kEntry + 4) + std::uint64_t{1};
    }
    if (n > entries_) {
      throw std::runtime_error(free_bytes().value_or(0) >= blocks * kBlock
                                   ? "there is no piece of the disk large enough for it"
                                   : "there isn't enough room on the disk");
    }
    auto d = directory_;
    const auto at = d.begin() + static_cast<std::ptrdiff_t>(n * kEntry),
               end = d.begin() + static_cast<std::ptrdiff_t>((entries_ + 1) * kEntry);
    std::copy_backward(at, end, end + static_cast<std::ptrdiff_t>(kEntry));
    const auto e = std::span(d).subspan(n * kEntry, kEntry);
    put_le16(e, 0, last % kBlock);
    put_le16(e, 2, start);
    put_le16(e, 4, start + blocks - 1);
    std::ranges::copy(name, e.begin() + 6);
    disk.write(*source_, (start + 1) * kBlock, data);
    disk.write(*source_, kBlock, d);
    return text(d, n);
  }

  void remove(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file) const override {
    auto d = directory_;
    const auto at = d.begin() + static_cast<std::ptrdiff_t>(file.more * kEntry),
               end = d.begin() + static_cast<std::ptrdiff_t>((entries_ + 1) * kEntry);
    std::copy(at + static_cast<std::ptrdiff_t>(kEntry), end, at);
    disk.write(*source_, kBlock, d);
  }

  std::string rename(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file,
                     std::string_view wanted) const override {
    auto d = directory_;
    std::ranges::copy(new_name(wanted, file.name), d.begin() + static_cast<std::ptrdiff_t>(file.more * kEntry + 6));
    disk.write(*source_, kBlock, d);
    return text(d, file.more);
  }

  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    const std::uint64_t sectors = source_->size() / kBlock;
    BlockUse use(sectors, "block");
    use.reserve(0);
    const auto directory_end = le16(directory_, 4);
    use.reserve(1, directory_end + std::uint64_t{1});

    auto d = directory_;
    bool write = false;
    for (std::size_t n = 1; n < entries_; ++n) {
      const auto at = n * kEntry;
      const auto path = text(n);
      const std::uint64_t start = le16(directory_, at + 2);
      std::uint64_t end = le16(directory_, at + 4);
      if (end < start || start >= sectors - 1 || end >= sectors - 1) {
        if (end < start || start >= sectors - 1) { // none of it can be found
          faults.add(path, "it isn't on the disk");
          continue;
        }
        end = sectors - 2;
        if (faults.add(path, "it goes on past the end of the disk", "it ends where the disk does")) {
          write = true;
          put_le16(d, at + 4, end);
        }
      }
      for (std::uint64_t block = start + 1; block <= end + 1; ++block) {
        (void)use.claim(block, path);
      }
    }
    use.note_shared(faults, false);
    if (faults.mended()) {
      if (write) {
        faults.disk().write(*source_, kBlock, d);
      }
      return;
    }

    const auto at = entries_ * kEntry;
    const auto disk_end = sectors - 1;
    if (le16(directory_, at + 2) != disk_end) {
      write = faults.add({}, "it keeps the wrong end of the disk", "the disk end is counted again") || write;
      if (faults.mended()) {
        put_le16(d, at + 2, disk_end);
      }
    }
    if (write) {
      faults.disk().write(*source_, kBlock, d);
    }
  }

private:
  [[nodiscard]] std::string new_name(std::string_view wanted, std::string_view but) const {
    constexpr std::size_t kName = 10;
    auto shown = plain_letters(wanted, "\"").substr(0, kName);
    if (shown.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    for (const auto& f : list(nullptr)) {
      if (f.name == shown && f.name != but) {
        throw std::runtime_error("there is a file called \"" + f.name + "\" on it already");
      }
    }
    shown.resize(kName, ' ');
    return shown;
  }
  [[nodiscard]] std::string text(std::size_t entry) const { return text(directory_, entry); }
  [[nodiscard]] static std::string text(std::span<const std::uint8_t> directory, std::size_t entry) {
    std::string out;
    for (std::size_t i = 6; i < kEntry; ++i) {
      const auto c = directory[entry * kEntry + i];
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

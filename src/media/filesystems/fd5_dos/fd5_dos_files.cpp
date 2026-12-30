// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/fd5_dos/fd5_dos.h"
#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"

#include <format>

// The disks of the Sord M5's FD-5 (devices/storage/floppy/formats/fd5_dos).

namespace vitrine::media {
namespace {

using devices::Fd5File;
using devices::Fd5Volume;

class Fd5Files : public FilingSystem {
public:
  Fd5Files(std::shared_ptr<const Source> source, Fd5Volume volume)
      : source_(std::move(source)), volume_(std::move(volume)) {}

  [[nodiscard]] std::string name() const override { return "FD-5 DOS"; }
  [[nodiscard]] std::string label() const override { return volume_.label; }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    return volume_.map.empty() ? std::nullopt : std::optional<std::uint64_t>(volume_.free_blocks() * Fd5Volume::kBlock);
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/ = nullptr) const override {
    std::vector<FileEntry> out;
    for (std::size_t i = 0; i < volume_.files.size(); ++i) {
      const Fd5File& file = volume_.files[i];
      FileEntry f;
      f.name = file.name;
      f.size = file.size;
      f.kind = file.basic() ? "BASIC" : std::format("load &{:04X}, start &{:04X}", file.loads_at, file.starts_at);
      f.where = i;
      out.push_back(std::move(f));
    }
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& entry) const override {
    const Fd5File& file = volume_.files.at(static_cast<std::size_t>(entry.where));
    FileData out;
    for (const std::size_t block : volume_.chain(file)) {
      const auto part = read_run(*source_, block * Fd5Volume::kBlock, Fd5Volume::kBlock);
      for (const auto& bad : part.bad) {
        out.bad.push_back({out.bytes.size() + bad.offset, bad.length});
      }
      out.bytes.insert(out.bytes.end(), part.bytes.begin(), part.bytes.end());
    }
    if (out.bytes.size() < file.size) {
      out.problem = "its chain of blocks is broken";
    } else {
      out.bytes.resize(file.size);
    }
    return out;
  }

  [[nodiscard]] bool can_check() const override { return true; }
  void check(Faults& faults) const override {
    BlockUse use(Fd5Volume::kBlocksOnSide, "block");
    for (const Fd5File& file : volume_.files) {
      for (const std::size_t block : volume_.chain(file)) {
        use.claim(block, file.name);
      }
    }
    use.note_shared(faults, false);
  }

private:
  std::shared_ptr<const Source> source_;
  Fd5Volume volume_;
};

} // namespace

std::unique_ptr<FilingSystem> open_fd5_dos(std::shared_ptr<const Source> source) {
  if (source->size() < Fd5Volume::kSide) {
    return nullptr;
  }
  auto volume = devices::read_fd5_volume(
      [&](std::size_t block) { return source->bytes(block * Fd5Volume::kBlock, Fd5Volume::kBlock); });
  return volume ? std::make_unique<Fd5Files>(std::move(source), std::move(*volume)) : nullptr;
}

} // namespace vitrine::media

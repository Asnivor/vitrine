// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/filesystems/filing_system.h"

#include <cstdint>
#include <format>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::media {

// The files found on a tape, in its order: a second file of the same name is a file of its own.
class TapeFiles final : public FilingSystem {
public:
  explicit TapeFiles(std::string name) : name_(std::move(name)) {}

  void append(FileEntry entry, FileData data) {
    if (entry.name.empty()) {
      entry.name = "(no name)";
    }
    entry.size = data.bytes.size();
    entry.where = data_.size();
    list_.push_back(std::move(entry));
    data_.push_back(std::move(data));
  }
  void set_name(std::string name) { name_ = std::move(name); }
  [[nodiscard]] bool empty() const { return list_.empty(); }

  [[nodiscard]] std::string name() const override { return name_; }
  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/) const override { return list_; }
  [[nodiscard]] FileData read(const FileEntry& file) const override {
    return file.where < data_.size() ? data_[static_cast<std::size_t>(file.where)] : FileData{};
  }

private:
  std::string name_;
  std::vector<FileEntry> list_;
  std::vector<FileData> data_;
};

// A name in the machine's own characters, the padding after it gone.
inline std::string tape_text(std::span<const std::uint8_t> name) {
  std::string s;
  for (const auto c : name) {
    s += c >= 0x20 && c < 0x7F ? std::string(1, static_cast<char>(c)) : std::format("{{{:02X}}}", c);
  }
  while (!s.empty() && s.back() == ' ') {
    s.pop_back();
  }
  while (s.ends_with("{00}")) {
    s.resize(s.size() - 4);
  }
  return s;
}

// The tapes and program files of the smaller machines, by the registry's id of the format: whether a whole file holds
// together as one, and its files (null for any other format).
[[nodiscard]] bool is_machine_tape(std::string_view format, std::span<const std::uint8_t> data);
[[nodiscard]] std::unique_ptr<TapeFiles> open_machine_tape(std::string_view format, std::span<const std::uint8_t> data);

// The HP-85's cartridges (hp80_tape.cpp).
[[nodiscard]] std::unique_ptr<TapeFiles> open_hp80_tape(std::span<const std::uint8_t> data);

// Whether a TRS-80's tape goes on, after its leader and A5, as a Level I machine writes it.
[[nodiscard]] bool is_level_1_tape(std::span<const std::uint8_t> data);

// The same for the tapes that share their files' extensions with other machines' (small_tapes.cpp).
[[nodiscard]] bool is_small_tape(std::string_view format, std::span<const std::uint8_t> data);
[[nodiscard]] std::unique_ptr<TapeFiles> open_small_tape(std::string_view format, std::span<const std::uint8_t> data);

} // namespace vitrine::media

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// An Apple II's or IIGS's hard disk image: ProDOS blocks in order, bare (.hdv, .po) or in a 2MG file. It is held whole,
// with a second copy as it was loaded, so that a state needs only the blocks written since.
class AppleBlockDisk {
public:
  static constexpr std::size_t kBlock = 512;

  static AppleBlockDisk load(std::vector<std::uint8_t> file, std::string_view extension);

  [[nodiscard]] std::uint32_t blocks() const { return static_cast<std::uint32_t>(dirty_.size()); }
  [[nodiscard]] std::span<const std::uint8_t> block(std::uint32_t index) const;
  void write(std::uint32_t index, std::span<const std::uint8_t> data);

  [[nodiscard]] bool write_protected() const { return protected_; }
  void set_write_protected(bool protect) { protected_ = protect; }
  [[nodiscard]] const std::string& extension() const { return extension_; }
  // The file as it now is, if it has been written to.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> written() const;

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] std::size_t offset(std::uint32_t index) const { return start_ + std::size_t{index} * kBlock; }

  std::vector<std::uint8_t> original_, file_;
  std::vector<bool> dirty_;
  std::uint32_t dirty_count_ = 0;
  std::size_t start_ = 0; // the first block in the file
  std::string extension_;
  bool protected_ = false;
};

} // namespace vitrine::devices

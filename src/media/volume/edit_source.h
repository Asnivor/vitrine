// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/volume/source.h"

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::media {

// A disk's bytes held in memory to be changed. A filing system on it reads what was last written.
class EditSource : public Source {
public:
  static constexpr std::size_t kUnit = 128; // no machine's sectors are smaller

  explicit EditSource(std::vector<std::uint8_t> data) : data_(std::move(data)), changed_(data_.size() / kUnit + 1) {}

  [[nodiscard]] std::uint64_t size() const override { return data_.size(); }
  bool read(std::uint64_t offset, std::span<std::uint8_t> out) const override;
  // Writes `bytes` where `view`, a source that reads this one, has `offset`. Throws std::runtime_error if any of it lies
  // outside the disk.
  void write(const Source& view, std::uint64_t offset, std::span<const std::uint8_t> bytes);

  [[nodiscard]] std::shared_ptr<EditSource> copy() const;
  [[nodiscard]] const std::vector<std::uint8_t>& data() const { return data_; }
  // By unit: whether anything in it was written to.
  [[nodiscard]] const std::vector<bool>& changed() const { return changed_; }

private:
  std::vector<std::uint8_t> data_;
  std::vector<bool> changed_;
};

} // namespace vitrine::media

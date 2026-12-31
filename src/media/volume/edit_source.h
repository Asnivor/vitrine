// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/volume/source.h"

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::media {

// A disk's bytes held in memory to be changed. A filing system on it reads what was last written.
class EditSource : public Source {
public:
  static constexpr std::size_t kUnit = 128; // no machine's sectors are smaller

  explicit EditSource(std::vector<std::uint8_t> data) : data_(std::move(data)), changed_(data_.size() / kUnit + 1) {}
  explicit EditSource(std::shared_ptr<const Source> source)
      : source_(std::move(source)), size_(source_->size()), changed_(source_units()) {}

  [[nodiscard]] std::uint64_t size() const override { return source_ != nullptr ? size_ : data_.size(); }
  bool read(std::uint64_t offset, std::span<std::uint8_t> out) const override;
  // Writes `bytes` where `view`, a source that reads this one, has `offset`. Throws std::runtime_error if any of it lies
  // outside the disk.
  void write(const Source& view, std::uint64_t offset, std::span<const std::uint8_t> bytes);

  // What some of its units held at one time: how a change is taken back, and made again.
  struct Unit {
    std::array<std::uint8_t, kUnit> bytes{};
    bool changed = false;
  };
  using Units = std::map<std::size_t, Unit>;
  // From now on, every unit is put into `journal` as it is before it is first written to. Null: no longer.
  // Gives back the journal there was.
  Units* keep(Units* journal);
  void restore(const Units& units);
  [[nodiscard]] Units now(const Units& like) const; // the same units as they are now

  [[nodiscard]] const std::vector<std::uint8_t>& data() const { return data_; }
  // A copy of `count` bytes, including changed units. This is convenient for format code; it is not used to save large
  // images.
  [[nodiscard]] std::vector<std::uint8_t> bytes(std::uint64_t offset, std::size_t count) const;
  // By unit: whether anything in it was written to.
  [[nodiscard]] const std::vector<bool>& changed() const { return changed_; }
  // The units kept over a source-backed image.
  [[nodiscard]] const Units& changed_units() const { return overlay_; }
  void units(std::uint64_t offset, std::span<std::uint8_t> out) const;

private:
  [[nodiscard]] std::size_t source_units() const {
    return static_cast<std::size_t>((size_ + kUnit - 1) / kUnit);
  }

  std::shared_ptr<const Source> source_;
  std::uint64_t size_ = 0;
  std::vector<std::uint8_t> data_;
  std::vector<bool> changed_;
  Units overlay_;
  Units* journal_ = nullptr;
};

} // namespace vitrine::media

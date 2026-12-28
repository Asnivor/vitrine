// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::devices::optical {

// A file that a disc's image is read from, piece by piece: one of gigabytes isn't loaded.
class DiscFile {
public:
  virtual ~DiscFile() = default;
  [[nodiscard]] virtual std::uint64_t size() const = 0;
  // Fills `out` with what is there from `offset` on. What lies past the end is left as it is, and false comes back.
  virtual bool read(std::uint64_t offset, std::span<std::uint8_t> out) const = 0;

  using Ptr = std::shared_ptr<const DiscFile>;
  [[nodiscard]] static Ptr of(std::vector<std::uint8_t> bytes);
  [[nodiscard]] static Ptr of(std::shared_ptr<const std::vector<std::uint8_t>> bytes);
  // Throws std::runtime_error when it can't be opened.
  [[nodiscard]] static Ptr open(const std::filesystem::path& path);
  // A part of another file.
  [[nodiscard]] static Ptr part(Ptr whole, std::uint64_t offset, std::uint64_t size);
  // Nothing but zeros: silence.
  [[nodiscard]] static Ptr zeros(std::uint64_t size);
};

} // namespace vitrine::devices::optical

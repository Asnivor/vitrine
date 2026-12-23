// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/preview/picture.h"

#include <cstdint>
#include <span>
#include <vector>

// Inside the library: what picture.cpp and picture_files.cpp share.
namespace vitrine::media {

constexpr std::uint32_t colour(int red, int green, int blue) {
  return static_cast<std::uint32_t>(red) | static_cast<std::uint32_t>(green) << 8 |
         static_cast<std::uint32_t>(blue) << 16 | 0xFF000000u;
}
constexpr std::uint32_t colour(std::uint32_t rrggbb) {
  return colour(static_cast<int>(rrggbb >> 16 & 0xFF), static_cast<int>(rrggbb >> 8 & 0xFF),
                static_cast<int>(rrggbb & 0xFF));
}

// A black picture of that size. Throws if no picture is that large.
[[nodiscard]] Picture blank_picture(std::int64_t width, std::int64_t height, double shape = 1);
inline void put(Picture& p, int x, int y, std::uint32_t rgba) {
  p.rgba[static_cast<std::size_t>(y) * static_cast<std::size_t>(p.width) + static_cast<std::size_t>(x)] = rgba;
}
// Bytes past the end read as zero: a picture that was cut short is shown as far as it goes.
class Bytes0 {
public:
  explicit Bytes0(std::span<const std::uint8_t> d) : d_(d) {}
  [[nodiscard]] int operator[](std::size_t i) const { return i < d_.size() ? d_[i] : 0; }
  [[nodiscard]] int little(std::size_t i) const { return (*this)[i] | (*this)[i + 1] << 8; }
  [[nodiscard]] int big(std::size_t i) const { return (*this)[i] << 8 | (*this)[i + 1]; }
  [[nodiscard]] std::int64_t big32(std::size_t i) const { return static_cast<std::int64_t>(big(i)) << 16 | big(i + 2); }
  [[nodiscard]] std::int64_t little32(std::size_t i) const {
    return static_cast<std::int64_t>(little(i + 2)) << 16 | little(i);
  }
  [[nodiscard]] std::size_t size() const { return d_.size(); }
  [[nodiscard]] std::span<const std::uint8_t> from(std::size_t i) const { return d_.subspan(std::min(i, d_.size())); }

private:
  std::span<const std::uint8_t> d_;
};
// Apple's PackBits, the Amiga's ByteRun1: `size` bytes from `at`, which goes on after them.
[[nodiscard]] std::vector<std::uint8_t> unpack_bits(const Bytes0& d, std::size_t& at, std::size_t size);

// PNG, GIF, BMP, PCX, ILBM and TGA; adds the one it is.
void add_picture_files(std::vector<PictureKind>& to, std::span<const std::uint8_t> file, const FileAbout& about);

} // namespace vitrine::media

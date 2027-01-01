// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/png_reader.h"

#include <miniz.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace vitrine {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::uint32_t kLongest = 16384;

enum ColourType : std::uint8_t { Grey = 0, Rgb = 2, Palette = 3, GreyAlpha = 4, Rgba = 6 };

struct Header {
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  unsigned depth = 0;
  unsigned type = 0;

  [[nodiscard]] unsigned channels() const {
    return type == Rgb ? 3 : type == Rgba ? 4 : type == GreyAlpha ? 2 : 1;
  }
  [[nodiscard]] bool valid() const {
    const bool deep = depth == 8 || depth == 16;
    const bool shallow = depth == 1 || depth == 2 || depth == 4;
    const bool fits = type == Grey      ? deep || shallow
                      : type == Palette ? depth == 8 || shallow
                                        : (type == Rgb || type == GreyAlpha || type == Rgba) && deep;
    return fits && width != 0 && height != 0 && width <= kLongest && height <= kLongest;
  }
};

[[noreturn]] void refuse() { throw std::runtime_error("a PNG picture that can't be read"); }

[[nodiscard]] int guess_of(std::uint8_t filter, int left, int up, int corner) {
  switch (filter) {
  case 0:
    return 0;
  case 1:
    return left;
  case 2:
    return up;
  case 3:
    return (left + up) / 2;
  case 4: {
    const int from_left = std::abs(up - corner);
    const int from_up = std::abs(left - corner);
    const int from_corner = std::abs(left + up - 2 * corner);
    return from_left <= from_up && from_left <= from_corner ? left : from_up <= from_corner ? up : corner;
  }
  default:
    refuse();
  }
}

} // namespace

Picture read_png(std::span<const std::byte> file) {
  const auto byte = [&](std::size_t at) { return std::to_integer<std::uint8_t>(file[at]); };
  const auto big_endian = [&](std::size_t at) {
    return std::uint32_t{byte(at)} << 24 | std::uint32_t{byte(at + 1)} << 16 | std::uint32_t{byte(at + 2)} << 8 |
           byte(at + 3);
  };
  constexpr std::array<std::uint8_t, 8> kSignature{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  for (std::size_t at = 0; at < kSignature.size(); ++at) {
    if (file.size() < 33 || byte(at) != kSignature[at]) {
      refuse();
    }
  }
  Header header;
  Bytes packed;
  std::array<std::uint32_t, 256> palette;
  palette.fill(0xFF000000u);
  for (std::size_t at = kSignature.size(); at + 12 <= file.size();) {
    const std::size_t size = big_endian(at);
    if (size > file.size() - at - 12) {
      refuse();
    }
    const std::size_t data = at + 8;
    const auto is = [&](std::string_view name) {
      return std::ranges::equal(name, file.subspan(at + 4, 4),
                                [](char letter, std::byte value) { return std::byte(letter) == value; });
    };
    if (is("IHDR") && size == 13) {
      header = {big_endian(data), big_endian(data + 4), byte(data + 8), byte(data + 9)};
      if (!header.valid() || byte(data + 12) != 0) {
        refuse();
      }
    } else if (is("PLTE")) {
      for (std::size_t entry = 0; entry < std::min<std::size_t>(256, size / 3); ++entry) {
        palette[entry] = (palette[entry] & 0xFF000000u) | big_endian(data + entry * 3 - 1) % 0x1000000u;
      }
    } else if (is("tRNS") && header.type == Palette) {
      for (std::size_t entry = 0; entry < std::min<std::size_t>(256, size); ++entry) {
        palette[entry] = (palette[entry] & 0xFFFFFFu) | std::uint32_t{byte(data + entry)} << 24;
      }
    } else if (is("IDAT")) {
      for (std::size_t from = 0; from < size; ++from) {
        packed.push_back(byte(data + from));
      }
    }
    at += size + 12;
  }
  if (header.depth == 0) {
    refuse();
  }
  const std::size_t bits = std::size_t{header.channels()} * header.depth;
  const std::size_t step = std::max<std::size_t>(1, bits / 8); // from a byte to the one it is guessed from
  const std::size_t stride = (header.width * bits + 7) / 8;
  Bytes raw((stride + 1) * header.height);
  auto raw_size = static_cast<mz_ulong>(raw.size());
  if (mz_uncompress(raw.data(), &raw_size, packed.data(), static_cast<mz_ulong>(packed.size())) != MZ_OK ||
      raw_size != raw.size()) {
    refuse();
  }
  Picture picture{static_cast<int>(header.width), static_cast<int>(header.height), {}};
  picture.pixels.reserve(std::size_t{header.width} * header.height);
  Bytes above(stride);
  Bytes row(stride);
  for (std::size_t y = 0; y < header.height; ++y) {
    const std::uint8_t* line = raw.data() + y * (stride + 1);
    for (std::size_t at = 0; at < stride; ++at) {
      const int left = at >= step ? row[at - step] : 0;
      const int corner = at >= step ? above[at - step] : 0;
      row[at] = static_cast<std::uint8_t>(line[at + 1] + guess_of(line[0], left, above[at], corner));
    }
    for (std::size_t x = 0; x < header.width; ++x) {
      const auto sample = [&](std::size_t channel) -> std::uint32_t {
        if (header.depth >= 8) {
          return row[(x * header.channels() + channel) * (header.depth / 8)];
        }
        const std::size_t bit = x * header.depth;
        return (row[bit / 8] >> (8 - header.depth - bit % 8)) & ((1u << header.depth) - 1);
      };
      if (header.type == Palette) {
        picture.pixels.push_back(palette[sample(0)]);
        continue;
      }
      const bool colour = header.type == Rgb || header.type == Rgba;
      const std::uint32_t scale = header.depth < 8 ? 255 / ((1u << header.depth) - 1) : 1;
      const std::uint32_t red = sample(0) * scale;
      const std::uint32_t green = colour ? sample(1) : red;
      const std::uint32_t blue = colour ? sample(2) : red;
      const std::uint32_t alpha = header.type == Rgba ? sample(3) : header.type == GreyAlpha ? sample(1) : 255;
      picture.pixels.push_back(alpha << 24 | red << 16 | green << 8 | blue);
    }
    std::swap(above, row);
  }
  return picture;
}

} // namespace vitrine

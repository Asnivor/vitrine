// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/aquariusplus/built_in_files.h"

#include "common/xz.h"

#include <algorithm>
#include <cstddef>
#include <stdexcept>

namespace vitrine::cores::aquariusplus {

std::vector<BuiltInFile> read_built_in_files(std::span<const std::uint8_t> image) {
  constexpr std::size_t kNamePlace = 17;
  constexpr std::size_t kMost = 0x100000;
  const auto word = [&](std::size_t at) { return static_cast<std::uint16_t>(image[at] | (image[at + 1] << 8)); };
  const auto double_word = [&](std::size_t at) {
    return static_cast<std::size_t>(word(at)) | (static_cast<std::size_t>(word(at + 2)) << 16);
  };
  const auto refuse = [] { throw std::runtime_error("This isn't the Aquarius+'s romfs.bin"); };
  std::vector<BuiltInFile> files;
  for (std::size_t at = 0;;) {
    if (at >= image.size()) {
      refuse();
    }
    const std::size_t record = image[at];
    if (record == 0) {
      break;
    }
    if (record <= kNamePlace || record > image.size() - at) {
      refuse();
    }
    const std::size_t start = double_word(at + 1);
    const std::size_t size = double_word(at + 5);
    const std::size_t packed = double_word(at + 13);
    if (start > image.size() || packed > image.size() - start || size > kMost) {
      refuse();
    }
    BuiltInFile file;
    const auto name = image.subspan(at + kNamePlace, record - kNamePlace);
    file.name.assign(name.begin(), std::ranges::find(name, std::uint8_t{0}));
    file.date = word(at + 9);
    file.time = word(at + 11);
    file.data = unpack_xz(image.subspan(start, packed), size);
    if (file.data.size() != size) {
      refuse();
    }
    files.push_back(std::move(file));
    at += record;
  }
  if (files.empty()) {
    refuse();
  }
  return files;
}

} // namespace vitrine::cores::aquariusplus

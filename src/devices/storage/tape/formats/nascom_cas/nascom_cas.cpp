// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/nascom_cas/nascom_cas.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <cstddef>
#include <utility>

namespace vitrine::devices {

std::vector<NascomCasBlock> read_nascom_cas(std::span<const std::uint8_t> image) {
  const auto valid_at = [&](std::size_t at) {
    if (at + 9 > image.size() || image[at] != 0xFF || image[at + 1] != 0xFF || image[at + 2] != 0xFF ||
        image[at + 3] != 0xFF) {
      return false;
    }
    const auto header = image.subspan(at + 4, 5);
    std::uint8_t sum = 0;
    for (int index = 0; index < 4; ++index) {
      sum = static_cast<std::uint8_t>(sum + header[static_cast<std::size_t>(index)]);
    }
    if (sum != header[4]) {
      return false;
    }
    const std::size_t length = header[2] == 0 ? 256 : header[2];
    if (at + 9 + length + 1 > image.size()) {
      return false;
    }
    std::uint8_t data_sum = 0;
    for (std::size_t index = 0; index < length; ++index) {
      data_sum = static_cast<std::uint8_t>(data_sum + image[at + 9 + index]);
    }
    return data_sum == image[at + 9 + length];
  };

  std::size_t at = 0;
  while (at + 9 <= image.size() && !valid_at(at)) {
    ++at;
  }
  if (at + 9 > image.size()) {
    throw TapeFormatError("Not a Nascom cassette image: no tape record found");
  }
  std::vector<NascomCasBlock> blocks;
  while (at + 9 <= image.size() && valid_at(at)) {
    const auto header = image.subspan(at + 4, 5);
    NascomCasBlock block;
    block.address = static_cast<std::uint16_t>(header[0] | (header[1] << 8));
    block.length_byte = header[2];
    block.number = header[3];
    block.header_checksum = header[4];
    const std::size_t length = block.length_byte == 0 ? 256 : block.length_byte;
    block.data.assign(image.begin() + static_cast<std::ptrdiff_t>(at + 9),
                      image.begin() + static_cast<std::ptrdiff_t>(at + 9 + length));
    block.data_checksum = image[at + 9 + length];
    blocks.push_back(std::move(block));
    // Between records the file keeps a short run of zero bytes; the last record is followed by the
    // emulator's optional auto-run command instead.
    at += 9 + length + 1;
    while (at < image.size() && image[at] == 0x00) {
      ++at;
    }
    if (at + 9 > image.size() || !valid_at(at)) {
      break;
    }
  }
  if (blocks.empty()) {
    throw TapeFormatError("Not a Nascom cassette image");
  }
  return blocks;
}

} // namespace vitrine::devices

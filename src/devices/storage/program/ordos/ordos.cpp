// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/ordos/ordos.h"

#include <algorithm>
#include <cstddef>
#include <stdexcept>
#include <string_view>

namespace vitrine::devices {

OrdosProgram read_ordos_program(std::span<const std::uint8_t> image) {
  constexpr std::size_t kHeader = 16;
  constexpr std::size_t kLoad = 8;
  constexpr std::size_t kLength = 10;
  constexpr std::size_t kTapeHeader = 0x4D; // a tape's name, gap, sync byte and addresses
  constexpr std::string_view kOriSignature = "Orion-128 file\r\n";
  const auto word = [&](std::size_t at) { return static_cast<std::uint16_t>(image[at] | (image[at + 1] << 8)); };
  const char* const kNotOne = "Not an Orion-128 program: its header doesn't fit its length";
  if (image.size() < kHeader) {
    throw std::runtime_error(kNotOne);
  }
  if (std::equal(kOriSignature.begin(), kOriSignature.end(), image.begin())) {
    image = image.subspan(kOriSignature.size());
  } else if (word(kLength) == 0 && image.size() > kTapeHeader) {
    image = image.subspan(kTapeHeader);
  }
  if (image.size() < kHeader || word(kLength) == 0 || image.size() - kHeader < word(kLength)) {
    throw std::runtime_error(kNotOne);
  }
  const auto bytes = image.subspan(kHeader, word(kLength));
  std::string name;
  for (const auto letter : image.first(kLoad)) {
    name += letter >= 0x20 && letter < 0x7F ? static_cast<char>(letter) : ' ';
  }
  name.erase(name.find_last_not_of(' ') + 1);
  return {word(kLoad), {bytes.begin(), bytes.end()}, name};
}

} // namespace vitrine::devices

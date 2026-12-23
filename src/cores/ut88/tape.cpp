// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ut88/tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cctype>

namespace vitrine::cores::ut88 {
namespace {

constexpr std::size_t kHeader = 4; // the first address and the last, high bytes first
constexpr std::uint8_t kSync = 0xE6;

std::string extension_of(std::string_view name) {
  const auto dot = name.rfind('.');
  std::string extension(dot == std::string_view::npos ? std::string_view{} : name.substr(dot + 1));
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return extension;
}

} // namespace

std::vector<std::string> tape_extensions() { return {"rku", "rk8", "rk", "pki", "gam"}; }

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view name) {
  // Some files begin with the byte that ends the leader and some with the first address.
  const bool has_sync = !image.empty() && image[0] == kSync;
  if (image.size() <= kHeader + (has_sync ? 1 : 0)) {
    throw devices::TapeFormatError("Not a tape of this machine: it is too short");
  }
  const auto bytes = has_sync ? image.subspan(1) : image;
  const int first = (bytes[0] << 8) | bytes[1];
  const int last = (bytes[2] << 8) | bytes[3];
  if (last < first || static_cast<std::size_t>(last - first + 1) > bytes.size() - kHeader) {
    throw devices::TapeFormatError("Not a tape of this machine: its addresses don't fit its length");
  }
  // The Micro-80's monitor of 1983 records at a third of the later ones' speed.
  const auto format = extension_of(name) == "rk8" ? devices::RkFormat::Rk60 : devices::RkFormat::Rk20;
  auto blocks = devices::read_rk_cas(bytes, format);
  for (auto& block : blocks) {
    block.add_info(devices::TapeInfo::Title, std::string(name));
  }
  return blocks;
}

} // namespace vitrine::cores::ut88

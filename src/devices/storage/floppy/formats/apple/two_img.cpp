// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/apple/two_img.h"

#include <stdexcept>
#include <string_view>

namespace vitrine::devices::apple_disk {

namespace {

constexpr std::size_t kHeaderSize = 64;
constexpr std::size_t kBlockSize = 512;
constexpr std::uint32_t kLocked = 0x80000000u;

std::uint32_t read_le32(std::span<const std::uint8_t> file, std::size_t at) {
  return static_cast<std::uint32_t>(file[at]) | (static_cast<std::uint32_t>(file[at + 1]) << 8) |
         (static_cast<std::uint32_t>(file[at + 2]) << 16) | (static_cast<std::uint32_t>(file[at + 3]) << 24);
}

} // namespace

std::optional<TwoImg> TwoImg::parse(std::span<const std::uint8_t> file) {
  if (file.size() < kHeaderSize || std::string_view(reinterpret_cast<const char*>(file.data()), 4) != "2IMG") {
    return std::nullopt;
  }
  TwoImg result;
  const std::uint32_t order = read_le32(file, 12);
  if (order > 2) {
    throw std::runtime_error("2MG image: unknown sector order");
  }
  result.order = static_cast<Order>(order);
  result.write_protected = (read_le32(file, 16) & kLocked) != 0;
  result.start = read_le32(file, 24);
  result.length = read_le32(file, 28);
  if (result.start == 0) {
    result.start = kHeaderSize;
  }
  if (result.length == 0) { // some early writers fill in only the number of blocks
    result.length = static_cast<std::size_t>(read_le32(file, 20)) * kBlockSize;
  }
  if (result.start > file.size() || result.length > file.size() - result.start) {
    throw std::runtime_error("2MG image: its data is cut short");
  }
  return result;
}

} // namespace vitrine::devices::apple_disk

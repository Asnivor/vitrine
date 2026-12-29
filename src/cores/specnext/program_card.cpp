// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/specnext/program_card.h"

#include "devices/storage/sd_card/fat32_card.h"
#include "devices/storage/sd_card/fat_volume.h"

#include <algorithm>
#include <cstddef>

namespace vitrine::cores::specnext {
namespace {

constexpr std::string_view kStartFile = "vitrine.run"; // has the path of the program to start

bool is_program_name(std::string_view name) {
  constexpr std::string_view kEnding = ".nex";
  return name.size() > kEnding.size() &&
         std::ranges::equal(name.substr(name.size() - kEnding.size()), kEnding, {},
                            [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
}

} // namespace

bool is_card_image(std::span<const std::uint8_t> bytes) {
  constexpr std::size_t kBlock = 512;
  return bytes.size() > kBlock && bytes.size() % kBlock == 0 && bytes[kBlock - 2] == 0x55 && bytes[kBlock - 1] == 0xAA;
}

std::optional<std::vector<std::uint8_t>> card_with(std::span<const emu::NamedFile> files) {
  std::vector<devices::CardFile> on_card;
  std::string start;
  const auto depth = [](std::string_view path) { return std::ranges::count(path, '/'); };
  for (const emu::NamedFile& file : files) {
    if (file.name.empty() || file.name.back() == '/') {
      continue;
    }
    on_card.push_back({file.name, {file.data.begin(), file.data.end()}});
    if (is_program_name(file.name) && (start.empty() || depth(file.name) < depth(start))) {
      start = file.name;
    }
  }
  if (start.empty()) {
    return std::nullopt;
  }
  on_card.push_back({std::string(kStartFile), {start.begin(), start.end()}});
  return devices::make_fat32_card(on_card);
}

std::string program_on(const devices::DiskImage& card) {
  const devices::FatVolume volume(card);
  const auto file = volume.good() ? volume.find(kStartFile) : std::nullopt;
  std::string path;
  if (file) {
    constexpr std::uint32_t kLongestPath = 1024;
    std::vector<std::uint8_t> bytes(std::min(file->size, kLongestPath));
    bytes.resize(volume.read(*file, 0, bytes));
    path.assign(bytes.begin(), bytes.end());
  }
  return path;
}

} // namespace vitrine::cores::specnext

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/fd5_dos/fd5_dos.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

constexpr std::size_t kTable = 0x1C, kEntry = 64, kLabel = 18, kNameSize = 9;
constexpr int kTracks = 40, kSectors = 16;

unsigned word(std::span<const std::uint8_t> d, std::size_t at) { return d[at] | d[at + 1] << 8; }

// Where the volume's parts are, in blocks
struct Layout {
  unsigned first_map = 0, last_map = 0, first_entries = 0, last_entries = 0;
};

std::optional<Layout> layout(std::span<const std::uint8_t> start) {
  if (start.size() < Fd5Volume::kBlock) {
    return std::nullopt;
  }
  const auto g = start.subspan(kTable);
  const Layout at{g[0x13], g[0x16], g[0x0A], g[0x0D]};
  const unsigned sides = g[3], first_data = g[0x19];
  const bool known = g[0] == kTracks && (sides == 1 || sides == 2) && g[5] == kSectors &&
                     word(g, 7) == kTracks * kSectors * sides && at.first_map != 0 && at.first_map <= at.last_map &&
                     at.last_map < at.first_entries && at.first_entries <= at.last_entries &&
                     at.last_entries < first_data;
  return known ? std::optional(at) : std::nullopt;
}

std::string text(std::span<const std::uint8_t> from) {
  std::string out;
  for (const auto c : from) {
    if (c == 0) {
      break;
    }
    out += c >= 0x20 && c < 0x7F ? static_cast<char>(c) : '?';
  }
  out.erase(out.find_last_not_of(' ') + 1);
  return out;
}

} // namespace

std::vector<std::size_t> Fd5Volume::chain(const Fd5File& file) const {
  std::vector<std::size_t> out;
  for (std::size_t at = file.first_block; at < map.size() && out.size() < map.size(); at = map[at]) {
    if (map[at] == kFree || map[at] == kSystem) {
      break;
    }
    out.push_back(at);
  }
  return out;
}

std::size_t Fd5Volume::free_blocks() const { return static_cast<std::size_t>(std::ranges::count(map, kFree)); }

bool is_fd5_disk(std::span<const std::uint8_t> start) { return layout(start).has_value(); }

std::optional<Fd5Volume> read_fd5_volume(const Fd5BlockReader& block) {
  const auto first = block(0);
  const auto at = layout(first);
  if (!at) {
    return std::nullopt;
  }
  Fd5Volume out;
  out.label = text(std::span(first).first(kLabel));
  for (unsigned b = at->first_entries; b <= at->last_entries; ++b) {
    const auto entries = block(b);
    if (entries.size() != Fd5Volume::kBlock) {
      return std::nullopt;
    }
    for (std::size_t i = 0; i < entries.size(); i += kEntry) {
      const auto e = std::span(entries).subspan(i, kEntry);
      if (e[0] == 0 || e[0] == 0xFF) {
        continue; // a free one
      }
      out.files.push_back({.name = text(e.subspan(2, kNameSize)),
                           .type = e[1],
                           .loads_at = static_cast<std::uint16_t>(word(e, 0x0B)),
                           .length = static_cast<std::uint16_t>(word(e, 0x0D)),
                           .starts_at = static_cast<std::uint16_t>(word(e, 0x0F)),
                           .first_block = word(e, 0x2F),
                           .blocks = word(e, 0x32),
                           .size = word(e, 0x35) * Fd5Volume::kBlock + e[0x3B]});
    }
  }
  for (unsigned b = at->first_map; b <= at->last_map; ++b) {
    const auto words = block(b);
    if (words.size() != Fd5Volume::kBlock) {
      out.map.clear();
      break;
    }
    for (std::size_t i = 0; i < words.size() && out.map.size() < Fd5Volume::kBlocksOnSide; i += 2) {
      out.map.push_back(static_cast<std::uint16_t>(word(words, i)));
    }
  }
  return out;
}

} // namespace vitrine::devices

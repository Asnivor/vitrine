// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/cpschanger/rom_set.h"

#include "common/crc32.h"
#include "cores/cpschanger/cartridge.h"
#include "cores/cpschanger/rom_table.h"

#include <algorithm>
#include <map>
#include <utility>

namespace vitrine::cores::cpschanger {
namespace {

using Bytes = std::vector<std::uint8_t>;
using Found = std::map<std::uint32_t, std::span<const std::uint8_t>>; // by their checksums

std::span<const Piece> pieces_of(const Pieces& pieces) {
  return std::span(kPieces).subspan(pieces.first, pieces.count);
}

bool is_whole(const RomSet& set, const Found& found) {
  return std::ranges::all_of(set.regions, [&](const Pieces& region) {
    return std::ranges::all_of(pieces_of(region), [&](const Piece& piece) { return found.contains(piece.checksum); });
  });
}

// `together` bytes of it, and then what is left of every `every`.
void put(Bytes& to, std::size_t at, std::span<const std::uint8_t> rom, std::size_t together, std::size_t every) {
  to.resize(std::max(to.size(), at + (rom.size() / together - 1) * every + together));
  for (std::size_t from = 0; from + together <= rom.size(); from += together, at += every) {
    std::ranges::copy(rom.subspan(from, together), to.begin() + static_cast<std::ptrdiff_t>(at));
  }
}

Bytes put_together(const Pieces& region, const Found& found) {
  Bytes bytes;
  for (const Piece& piece : pieces_of(region)) {
    const auto rom = found.at(piece.checksum);
    switch (piece.layout) {
    case Layout::Plain:
      put(bytes, piece.at, rom, rom.size(), rom.size());
      break;
    case Layout::Second:
      put(bytes, piece.at, rom, 1, 2);
      break;
    case Layout::Pairs:
      put(bytes, piece.at, rom, rom.size(), rom.size());
      for (std::size_t at = piece.at; at + 1 < piece.at + rom.size(); at += 2) {
        std::swap(bytes[at], bytes[at + 1]);
      }
      break;
    case Layout::Eighth:
      put(bytes, piece.at, rom, 1, 8);
      break;
    case Layout::Two:
      put(bytes, piece.at, rom, 2, 8);
      break;
    }
  }
  return bytes;
}

} // namespace

std::optional<Bytes> cps_from_set(std::span<const emu::NamedFile> files) {
  constexpr std::size_t kLeast = 0x8000; // the PALs' contents and texts are smaller
  Found found;
  for (const emu::NamedFile& file : files) {
    if (file.data.size() >= kLeast) {
      found.emplace(crc32(file.data), file.data);
    }
  }
  const auto set = std::ranges::find_if(kRomSets, [&](const RomSet& known) { return is_whole(known, found); });
  if (set == kRomSets.end()) {
    return std::nullopt;
  }
  Bytes image(CpsFile::kHeadSize);
  std::ranges::copy(CpsFile::kMagic, image.begin());
  image[5] = static_cast<std::uint8_t>(set->game);
  image[6] = static_cast<std::uint8_t>(set->chip);
  image[7] = static_cast<std::uint8_t>(set->pal);
  image[8] = set->player3;
  image[9] = set->player4;
  std::size_t size_at = 16;
  for (const Pieces& region : set->regions) {
    const Bytes bytes = put_together(region, found);
    for (std::size_t byte = 0; byte < 4; ++byte) {
      image[size_at + byte] = static_cast<std::uint8_t>(bytes.size() >> byte * 8 & 0xFF);
    }
    size_at += 4;
    image.insert(image.end(), bytes.begin(), bytes.end());
  }
  return image;
}

} // namespace vitrine::cores::cpschanger

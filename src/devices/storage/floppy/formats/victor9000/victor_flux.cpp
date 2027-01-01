// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/a2r/a2r.h"
#include "devices/storage/floppy/formats/victor9000/victor_disk.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr std::int64_t kFraction = 256; // of a tick

// A capture's bits, one a byte. The reading drive turned at one speed for the whole disk, so a bit's length follows
// from the turn's and from how many bits a track of its zone has; from there on it follows what is read.
std::vector<std::uint8_t> read_bits(const A2rCapture& capture, std::uint32_t bits_in_turn) {
  std::vector<std::uint8_t> bits;
  const std::int64_t usual = static_cast<std::int64_t>(capture.loop_ticks) * kFraction / bits_in_turn;
  if (usual == 0) {
    return bits;
  }
  const std::int64_t shortest = usual - usual / 10;
  const std::int64_t longest = usual + usual / 10;
  std::int64_t cell = usual;
  std::int64_t since = 0; // the last reversal's place in its bit
  std::uint32_t gap = 0;
  bits.reserve(static_cast<std::size_t>(bits_in_turn) * 5 / 2);
  for (const std::uint8_t ticks : capture.flux) {
    gap += ticks;
    if (ticks == 0xFF) {
      continue;
    }
    since += static_cast<std::int64_t>(gap) * kFraction;
    gap = 0;
    const std::int64_t count = (since + cell / 2) / cell;
    if (count <= 0) {
      continue; // a second reversal within a bit
    }
    const std::int64_t late = since - count * cell;
    bits.insert(bits.end(), static_cast<std::size_t>(count - 1), std::uint8_t{0});
    bits.push_back(1);
    cell = std::clamp(cell + late / (count * 32), shortest, longest);
    since = late / 2;
  }
  return bits;
}

struct Turn {
  std::size_t from = 0;
  std::size_t bits = 0;
};

// One turn of them, cut where what was read comes round again, so that a sector may lie across the ends. A capture of a
// single turn is cut at its end.
Turn find_turn(std::span<const std::uint8_t> bits, std::uint32_t bits_in_turn) {
  constexpr std::size_t kPattern = 400; // longer than any gap and sync
  constexpr std::size_t kStep = 1000;
  const std::size_t slack = bits_in_turn / 25;
  const std::size_t least = bits_in_turn - slack;
  for (std::size_t from = 0; from + bits_in_turn + slack + kPattern <= bits.size(); from += kStep) {
    const auto pattern = bits.subspan(from, kPattern);
    const auto within = bits.subspan(from + least, 2 * slack + kPattern);
    const auto found = std::ranges::search(within, pattern);
    if (found.empty()) {
      continue;
    }
    // (a sector filled with one value looks the same in many places)
    const auto after = static_cast<std::size_t>(found.begin() - within.begin()) + 1;
    if (std::ranges::search(within.subspan(after), pattern).empty()) {
      return {from, least + after - 1};
    }
  }
  return {0, std::min<std::size_t>(bits.size(), bits_in_turn)};
}

GcrDisk::Track read_turn(const A2rCapture& capture, std::uint32_t bits_in_turn) {
  const std::vector<std::uint8_t> bits = read_bits(capture, bits_in_turn);
  const Turn turn = find_turn(bits, bits_in_turn);
  GcrDisk::Track track;
  track.bit_count = static_cast<std::uint32_t>(turn.bits);
  track.bits.resize((turn.bits + 7) / 8);
  for (std::uint32_t at = 0; at < track.bit_count; ++at) {
    track.set_bit(at, bits[turn.from + at] != 0);
  }
  return track;
}

} // namespace

VictorDisk VictorDisk::from_flux(std::span<const std::uint8_t> image) {
  A2rImage flux;
  try {
    flux = parse_a2r(image);
  } catch (const A2rError& error) {
    throw GcrFormatError(error.what());
  }
  VictorDisk disk;
  std::array<int, kAllTracks> best{};
  int readable = 0;
  for (const A2rCapture& capture : flux.captures) {
    const int side = capture.location & 1;
    const int track = capture.location >> 1;
    if (capture.kind == A2rCapture::Kind::kBits || capture.loop_ticks == 0 || track >= kTracks) {
      continue;
    }
    // Of several readings of a track, the one with the most sectors that are right.
    const std::size_t which = index(side, track);
    if (best[which] == sectors_of(side, track)) {
      continue;
    }
    Track before = std::exchange(disk.tracks_[which], read_turn(capture, bits_of(side, track)));
    int good = 0;
    for (int sector = 0; sector < sectors_of(side, track); ++sector) {
      good += disk.read_sector(side, track, sector) ? 1 : 0;
    }
    if (before.bit_count != 0 && good <= best[which]) {
      disk.tracks_[which] = std::move(before);
      continue;
    }
    readable += good - best[which];
    best[which] = good;
    disk.double_sided_ = disk.double_sided_ || (side == 1 && good != 0);
  }
  if (readable == 0) {
    throw GcrFormatError("This flux image has no sector of a Victor 9000 disk.");
  }
  disk.write_protected = flux.write_protected;
  return disk;
}

} // namespace vitrine::devices

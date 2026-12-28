// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// NIB from its documented layout (the C64 Preservation Project's nibtools: the "MNIB-1541-RAW" header, the
// (half-track, density) pairs, 8K a track) and NBZ as LZ77 in the Basic Compression Library's stream format. The
// revolution finding is Vitrine's own: no code is taken from nibtools.

#include "devices/storage/floppy/formats/nib/nib.h"

#include <algorithm>
#include <cstring>
#include <optional>

namespace vitrine::devices {

namespace {

constexpr char kSignature[] = "MNIB-1541-RAW";
constexpr std::size_t kHeader = 0x100, kTrackBytes = 0x2000;

// A track's nominal length in bytes at 300 rpm, by speed zone.
std::size_t nominal_bytes(int zone) {
  static constexpr std::size_t kBytes[4] = {6250, 6666, 7142, 7692};
  return kBytes[zone & 3];
}

std::optional<std::vector<std::uint8_t>> lz(std::span<const std::uint8_t> in, std::size_t limit) {
  std::vector<std::uint8_t> out;
  if (in.empty()) {
    return out;
  }
  const std::uint8_t marker = in[0];
  std::size_t at = 1;
  const auto var = [&](std::uint32_t& v) {
    v = 0;
    for (int n = 0; n < 5; ++n) {
      if (at >= in.size()) {
        return false;
      }
      const std::uint8_t b = in[at++];
      v = v << 7 | (b & 0x7F);
      if ((b & 0x80) == 0) {
        return true;
      }
    }
    return false;
  };
  while (at < in.size() && out.size() < limit) {
    const std::uint8_t symbol = in[at++];
    if (symbol != marker) {
      out.push_back(symbol);
      continue;
    }
    if (at >= in.size()) {
      return std::nullopt;
    }
    if (in[at] == 0) {
      out.push_back(marker);
      ++at;
      continue;
    }
    std::uint32_t length = 0, offset = 0;
    if (!var(length) || !var(offset) || offset == 0 || offset > out.size()) {
      return std::nullopt;
    }
    for (std::uint32_t i = 0; i < length && out.size() < limit; ++i) {
      out.push_back(out[out.size() - offset]);
    }
  }
  return out;
}

bool has_signature(std::span<const std::uint8_t> data) {
  return data.size() >= kHeader && std::memcmp(data.data(), kSignature, sizeof kSignature - 1) == 0;
}

} // namespace

std::vector<std::uint8_t> lz_decompress(std::span<const std::uint8_t> in) {
  auto out = lz(in, std::size_t{64} << 20);
  if (!out) {
    throw GcrFormatError("The NBZ image's compressed data is damaged.");
  }
  return std::move(*out);
}

bool is_nib(std::span<const std::uint8_t> data) { return has_signature(data); }

bool is_nbz(std::span<const std::uint8_t> data) {
  if (has_signature(data)) {
    return false;
  }
  const auto head = lz(data, kHeader);
  return head && has_signature(*head);
}

NibRevolution find_revolution(std::span<const std::uint8_t> raw, std::size_t nominal) {
  // the length whose shift matches the read best, within 6% of the nominal (drives turn at 300 rpm, give or
  // take), leaving at least 256 bytes to compare
  if (raw.size() < 256 + nominal * 94 / 100) {
    return {};
  }
  const std::size_t lo = nominal * 94 / 100, hi = std::min(nominal * 106 / 100, raw.size() - 256);
  // first, a sector header and the same header a revolution later (the read slips bits in places, which spoils
  // the byte matching below, but the headers are framed afresh after each sync)
  for (std::size_t i = 1; i + 10 + lo <= raw.size(); ++i) {
    if (raw[i] != 0x52 || raw[i - 1] != 0xFF) {
      continue;  // (a header's GCR starts $52: the $08 block mark)
    }
    std::size_t sync = i;
    while (sync > 0 && raw[sync - 1] == 0xFF) {
      --sync;
    }
    for (std::size_t j = i + lo; j <= i + hi && j + 10 <= raw.size(); ++j) {
      if (raw[j - 1] == 0xFF && std::equal(raw.begin() + static_cast<std::ptrdiff_t>(i),
                                           raw.begin() + static_cast<std::ptrdiff_t>(i + 10),
                                           raw.begin() + static_cast<std::ptrdiff_t>(j))) {
        if (sync + (j - i) <= raw.size()) {
          return {sync, j - i};
        }
      }
    }
  }
  std::size_t best = 0;
  double best_score = 0.0;
  for (std::size_t p = lo; p <= hi; ++p) {
    const std::size_t overlap = raw.size() - p;
    std::size_t same = 0;
    for (std::size_t i = 0; i < overlap; ++i) {
      same += raw[i] == raw[i + p] ? 1 : 0;
    }
    const double score = static_cast<double>(same) / static_cast<double>(overlap);
    const auto dist = [&](std::size_t x) { return x > nominal ? x - nominal : nominal - x; };
    if (score > best_score + 1e-9 || (score > best_score - 1e-9 && best != 0 && dist(p) < dist(best))) {
      best_score = score;
      best = p;
    }
  }
  if (best == 0 || best_score < 0.6) {
    return {};
  }
  // start at a sync, so that the seam (where the read was matched with itself) falls before one, in a gap
  NibRevolution r{0, best};
  for (std::size_t i = 1; i + best <= raw.size(); ++i) {
    if (raw[i] == 0xFF && raw[i - 1] != 0xFF) {
      r.start = i;
      break;
    }
  }
  return r;
}

GcrDisk load_nib(std::span<const std::uint8_t> data) {
  std::vector<std::uint8_t> unpacked;
  if (!has_signature(data)) {
    if (!is_nbz(data)) {
      throw GcrFormatError("Not a NIB or NBZ image (no MNIB-1541-RAW signature).");
    }
    unpacked = lz_decompress(data);
    data = unpacked;
  }
  GcrDisk disk;
  std::size_t at = kHeader;
  for (std::size_t entry = 0x10; entry + 1 < kHeader && at + kTrackBytes <= data.size(); entry += 2) {
    const int half = data[entry];
    if (half == 0) {
      break;
    }
    const int zone = data[entry + 1] & 3;
    const auto raw = data.subspan(at, kTrackBytes);
    at += kTrackBytes;
    if (half < 2 || half - 2 >= GcrDisk::kHalfTracks) {
      continue;
    }
    auto& track = disk.tracks[static_cast<std::size_t>(half - 2)];
    track.zone = static_cast<std::uint8_t>(zone);
    if (std::ranges::all_of(raw, [](std::uint8_t b) { return b == 0xFF; })) {
      // all sync (a "killer" track)
      track.bits.assign(nominal_bytes(zone), 0xFF);
    } else if (std::ranges::none_of(raw, [](std::uint8_t b) { return b == 0xFF; })) {
      continue;  // no sync: unformatted, or nothing the drive could frame
    } else if (const auto r = find_revolution(raw, nominal_bytes(zone)); r.length != 0) {
      track.bits.assign(raw.begin() + static_cast<std::ptrdiff_t>(r.start),
                        raw.begin() + static_cast<std::ptrdiff_t>(r.start + r.length));
    } else {
      // nothing repeats (a track the drive couldn't read twice alike): its nominal length from the start
      track.bits.assign(raw.begin(), raw.begin() + static_cast<std::ptrdiff_t>(nominal_bytes(zone)));
    }
    track.bit_count = static_cast<std::uint32_t>(track.bits.size() * 8);
  }
  disk.pristine = std::make_shared<const std::array<GcrDisk::Track, GcrDisk::kHalfTracks>>(disk.tracks);
  return disk;
}

} // namespace vitrine::devices

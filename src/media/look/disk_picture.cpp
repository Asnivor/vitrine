// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/look/disk_picture.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

namespace vitrine::media {
namespace {

// Of the picture's half width.
constexpr double kEdge = 0.985, kFirstTrack = 0.95, kLastTrack = 0.36, kHub = 0.24, kHole = 0.10;
constexpr int kFine = 2;       // each pixel is the mean of so many, across and down
constexpr int kSteps = 4096;   // round a track
constexpr double kBetween = 0.14; // of a track's width: the line to the next one

struct Colour {
  double r = 0, g = 0, b = 0;
  Colour operator*(double by) const { return {r * by, g * by, b * by}; }
  Colour& operator+=(const Colour& o) {
    r += o.r;
    g += o.g;
    b += o.b;
    return *this;
  }
};
// The tool's own colours (ui/theme.rcss, .mt-sector).
constexpr Colour kGood{0x3F, 0x66, 0xC4}, kBad{0xE0, 0x60, 0x4F}, kWeak{0xE6, 0xB0, 0x4A}, kDeleted{0x9A, 0x6F, 0xE0},
    kNone{0x4A, 0x54, 0x68}, kPicked{0xFF, 0xFF, 0xFF}, kSurface{0x5C, 0x62, 0x70}, kBare{0x1E, 0x23, 0x2E},
    kDisk{0x16, 0x1A, 0x24}, kRing{0x3A, 0x42, 0x54}, kMark{0x8B, 0x95, 0xA7};

Colour colour_of(const MapSector& s) {
  return !s.id_ok || !s.data_ok ? kBad : !s.has_data ? kNone : s.weak ? kWeak : s.deleted ? kDeleted : kGood;
}

// A track, made ready to be asked for its colour anywhere round it.
struct Ring {
  std::vector<int> sectors = std::vector<int>(kSteps, -1); // which one is at each step
  const MapTrack* track = nullptr;
  int index = -1; // its place in the map

  [[nodiscard]] Colour at(double round, bool picked_track, int picked_sector) const {
    if (track == nullptr) {
      return kBare;
    }
    const auto step = std::min(static_cast<std::size_t>(round * kSteps), static_cast<std::size_t>(kSteps - 1));
    double shade = 0.85;
    if (!track->surface.empty()) {
      const auto n = std::min(static_cast<std::size_t>(round * static_cast<double>(track->surface.size())),
                              track->surface.size() - 1);
      shade = 0.55 + 0.75 * track->surface[n] / 255.0;
    } else if (track->encoding.empty() && track->sectors.empty()) {
      return kBare;
    }
    const int sector = sectors[step];
    if (sector < 0) {
      return kSurface * (track->surface.empty() ? 0.45 : shade * 0.6);
    }
    if (picked_track && sector == picked_sector) {
      return kPicked;
    }
    return colour_of(track->sectors[static_cast<std::size_t>(sector)]) * (picked_track ? shade * 1.25 : shade);
  }
};

std::vector<Ring> rings_of(const DiskMap& map, int side) {
  std::vector<Ring> rings(static_cast<std::size_t>(std::max(1, map.cylinders)));
  for (std::size_t i = 0; i < map.tracks.size(); ++i) {
    const auto& t = map.tracks[i];
    if (t.side != side || t.cylinder < 0 || t.cylinder >= static_cast<int>(rings.size())) {
      continue;
    }
    auto& ring = rings[static_cast<std::size_t>(t.cylinder)];
    if (ring.track != nullptr && t.number != std::floor(t.number)) {
      continue; // a Commodore's half track is in the whole one's place
    }
    ring.track = &t;
    ring.index = static_cast<int>(i);
    std::ranges::fill(ring.sectors, -1);
    for (std::size_t s = 0; s < t.sectors.size(); ++s) {
      const int first = static_cast<int>(t.sectors[s].start * kSteps);
      const int count = std::clamp(static_cast<int>(t.sectors[s].length * kSteps), 4, kSteps);
      for (int n = 0; n < count; ++n) {
        ring.sectors[static_cast<std::size_t>((first + n) % kSteps)] = static_cast<int>(s);
      }
    }
  }
  return rings;
}

// Where a point, measured from the middle, is round the disk: 0 at the top, on clockwise to 1.
double round_of(double x, double y) {
  const double turn = std::atan2(x, -y) / (2 * std::numbers::pi);
  return turn < 0 ? turn + 1 : turn;
}

} // namespace

Picture disk_picture(const DiskMap& map, int side, int size, int track, int sector) {
  const auto rings = rings_of(map, side);
  const double each = (kFirstTrack - kLastTrack) / static_cast<double>(rings.size());
  Picture out;
  out.width = out.height = size;
  out.rgba.resize(static_cast<std::size_t>(size) * static_cast<std::size_t>(size));
  const double fine = size * kFine / 2.0;
  std::size_t at = 0;
  for (int py = 0; py < size; ++py) {
    for (int px = 0; px < size; ++px) {
      Colour sum;
      int covered = 0;
      for (int sub = 0; sub < kFine * kFine; ++sub) {
        const double x = (px * kFine + sub % kFine + 0.5) / fine - 1, y = (py * kFine + sub / kFine + 0.5) / fine - 1;
        const double r = std::sqrt(x * x + y * y);
        if (r > kEdge || r < kHole) {
          continue;
        }
        ++covered;
        const double in = (kFirstTrack - r) / each;
        if (in >= 0 && in < static_cast<double>(rings.size())) {
          const auto& ring = rings[static_cast<std::size_t>(in)];
          const double across = in - std::floor(in);
          const auto c = ring.at(round_of(x, y), ring.index >= 0 && ring.index == track, sector);
          sum += c * (across < kBetween ? 0.55 : 1);
        } else if (r > kFirstTrack && std::abs(x) < 0.006) {
          sum += y < 0 ? kMark : kDisk; // the index: where every track starts
        } else {
          sum += r < kHub ? kRing : kDisk;
        }
      }
      if (covered != 0) {
        const auto level = [&](double v) { return static_cast<std::uint32_t>(std::clamp(v / covered, 0.0, 255.0)); };
        const auto alpha = static_cast<std::uint32_t>(255 * covered / (kFine * kFine));
        out.rgba[at] = level(sum.r) | level(sum.g) << 8 | level(sum.b) << 16 | alpha << 24;
      }
      ++at;
    }
  }
  return out;
}

DiskPlace disk_place(const DiskMap& map, int side, double x, double y) {
  const auto rings = rings_of(map, side);
  x = x * 2 - 1;
  y = y * 2 - 1;
  const double each = (kFirstTrack - kLastTrack) / static_cast<double>(rings.size());
  const double in = (kFirstTrack - std::sqrt(x * x + y * y)) / each;
  if (in < 0 || in >= static_cast<double>(rings.size())) {
    return {};
  }
  const auto& ring = rings[static_cast<std::size_t>(in)];
  DiskPlace place{ring.index, -1};
  if (ring.track == nullptr) {
    return place;
  }
  const double at = round_of(x, y);
  double nearest = 2;
  for (std::size_t i = 0; i < ring.track->sectors.size(); ++i) {
    double before = at - ring.track->sectors[i].start;
    before += before < 0 ? 1 : 0;
    if (before < nearest) {
      nearest = before;
      place.sector = static_cast<int>(i);
    }
  }
  return place;
}

} // namespace vitrine::media

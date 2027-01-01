// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/flux/flux_tools.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/amiga_format.h"
#include "devices/storage/floppy/media/fm_format.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>
#include <string>

namespace vitrine::devices {

namespace {

constexpr std::string_view kSetMagic = "VITFLUXSET";

} // namespace

std::int64_t nominal_cell_time(std::span<const std::int64_t> flux) {
  // Noise (an unformatted track) spreads evenly, so it passes for neither. A double-density track has nothing as
  // short as two or three of these cells, but its shortest interval is four of them: that alone doesn't count.
  const auto fits = [&](std::int64_t cell) {
    std::size_t near = 0;
    std::size_t shorter = 0;
    for (const auto f : flux) {
      const auto n = (f + cell / 2) / cell;
      if (n >= 2 && n <= 4 && std::abs(f - n * cell) * 10 <= cell * 3) {
        ++near;
        shorter += n <= 3 ? 1 : 0;
      }
    }
    return near * 20 >= flux.size() * 17 && shorter * 3 >= flux.size();
  };
  if (flux.empty()) {
    return kDefaultCellTimeNs;
  }
  constexpr std::int64_t kHighDensityAt300Rpm = kHighDensityCellTimeNs * 6 / 5;
  for (const auto cell : {kHighDensityCellTimeNs, kHighDensityAt300Rpm}) {
    if (fits(cell)) {
      return cell;
    }
  }
  return kDefaultCellTimeNs;
}

std::vector<std::uint8_t> flux_to_cells(std::span<const std::int64_t> flux, std::int64_t cell_time_ns, int& cell_count,
                                        std::vector<std::uint32_t>* timing) {
  // Seed the cell estimate from this track's own flux: total time over total cells, iterated so the
  // classification settles (long gap and index intervals are left out of the average).
  double cell = static_cast<double>(cell_time_ns);
  for (int iter = 0; iter < 4; ++iter) {
    std::int64_t sum_ns = 0;
    std::int64_t sum_cells = 0;
    for (const auto f : flux) {
      int n = static_cast<int>(static_cast<double>(f) / cell + 0.5);
      n = std::max(n, 1);
      if (n > 5) {
        continue;
      }
      sum_ns += f;
      sum_cells += n;
    }
    if (sum_cells == 0) {
      break;
    }
    // a dump won't be off by more than about 15%
    cell = std::clamp(static_cast<double>(sum_ns) / static_cast<double>(sum_cells),
                      static_cast<double>(cell_time_ns) * 0.85, static_cast<double>(cell_time_ns) * 1.15);
  }

  // The loop: `centre` stays fixed and `freq` accumulates the per-cell rate error, so the working
  // period follows slow drift while the small gain averages out jitter. Clamped to +/-20%.
  constexpr double kKi = 0.01;
  const double centre = cell;
  double freq = 0.0;
  const double lo = centre * 0.80;
  const double hi = centre * 1.20;
  std::vector<bool> cells;
  cells.reserve(flux.size() * 3);
  std::int64_t elapsed_ns = 0; // the time at the start of this interval's first cell
  if (timing != nullptr) {
    timing->clear();
    timing->push_back(0);
  }
  // A transition that came late makes its own interval long and the next one short: this much of the error is carried
  // over, so that the two are put right together. (Without it a worn high-density dump lost 43 of its 1,232 sectors.)
  constexpr double kPhaseKept = 0.6;
  double phase = 0.0;
  for (const auto f : flux) {
    const double period = std::clamp(centre + freq, lo, hi);
    const double at = static_cast<double>(f) + phase;
    int n = static_cast<int>(at / period + 0.5);
    n = std::max(n, 1);
    phase = 0;
    if (n <= 5) { // follow real data intervals, not long gaps
      freq += (at / n - period) * kKi;
      phase = (at - n * period) * kPhaseKept;
    }
    const auto first = static_cast<std::int64_t>(cells.size());
    for (int c = 0; c < n - 1; ++c) {
      cells.push_back(false);
    }
    cells.push_back(true);  // the flux transition, on the last cell
    if (timing != nullptr) {
      // the interval's cells share its time evenly; an entry falls at the start of each cell on a stride
      // boundary among them (cell 0's is the table's first)
      const auto end = static_cast<std::int64_t>(cells.size());
      constexpr std::int64_t kStride = MfmTrack::kTimingStride;
      for (std::int64_t entry = std::max(kStride, (first + kStride - 1) / kStride * kStride); entry < end;
           entry += kStride) {
        timing->push_back(static_cast<std::uint32_t>(elapsed_ns + f * (entry - first) / n));
      }
    }
    elapsed_ns += f;
  }
  if (timing != nullptr) {
    timing->push_back(static_cast<std::uint32_t>(elapsed_ns));
  }

  cell_count = static_cast<int>(cells.size());
  std::vector<std::uint8_t> packed((cells.size() + 7) >> 3);
  for (std::size_t i = 0; i < cells.size(); ++i) {
    if (cells[i]) {
      packed[i >> 3] |= static_cast<std::uint8_t>(1 << (i & 7));
    }
  }
  return packed;
}

std::shared_ptr<const MfmTrack> best_revolution(std::span<const std::int64_t> flux, std::span<const int> cuts,
                                                std::int64_t cell_time_ns) {
  std::vector<std::span<const std::int64_t>> revolutions;
  for (std::size_t i = 0; i + 1 < cuts.size(); ++i) {
    const int from = std::clamp(cuts[i], 0, static_cast<int>(flux.size()));
    const int to = std::clamp(cuts[i + 1], 0, static_cast<int>(flux.size()));
    if (to - from > 1000) {
      revolutions.push_back(flux.subspan(static_cast<std::size_t>(from), static_cast<std::size_t>(to - from)));
    }
  }
  if (revolutions.empty()) {
    revolutions.push_back(flux);  // no whole revolution between index pulses: the capture as one pass
  }

  std::vector<std::shared_ptr<const MfmTrack>> tracks;
  tracks.reserve(revolutions.size());
  for (const auto rev : revolutions) {
    std::vector<std::uint32_t> timing;
    int count = 0;
    auto packed = flux_to_cells(rev, cell_time_ns, count, &timing);
    if (count == 0) {
      tracks.push_back(nullptr);
      continue;
    }
    tracks.push_back(
        std::make_shared<const MfmTrack>(std::move(packed), count, std::vector<std::uint8_t>{}, std::move(timing)));
  }
  const auto base = best_revolution(tracks);
  if (base >= tracks.size()) {
    return nullptr;
  }
  auto weak = tracks.size() > 1 ? weak_sector_mask(tracks, base) : std::vector<std::uint8_t>{};
  if (weak.empty()) {
    return tracks[base];
  }
  std::vector<std::uint32_t> timing;
  int count = 0;
  auto packed = flux_to_cells(revolutions[base], cell_time_ns, count, &timing);
  return std::make_shared<const MfmTrack>(std::move(packed), count, std::move(weak), std::move(timing));
}

std::vector<std::uint8_t> weak_sector_mask(std::span<const std::shared_ptr<const MfmTrack>> revolutions,
                                           std::size_t base) {
  if (base >= revolutions.size() || revolutions[base] == nullptr) {
    return {};
  }
  WeakBitRng rng;
  const auto base_locs = mfm_format::decode_sector_locations(*revolutions[base], rng);
  if (base_locs.empty()) {
    return {};
  }
  std::map<std::uint8_t, std::vector<std::vector<std::uint8_t>>> copies;
  for (const auto& revolution : revolutions) {
    if (revolution == nullptr) {
      continue;
    }
    WeakBitRng revolution_rng;
    for (const auto& loc : mfm_format::decode_sector_locations(*revolution, revolution_rng)) {
      copies[loc.sector.r].push_back(loc.sector.data);
    }
  }
  std::vector<bool> weak(static_cast<std::size_t>(revolutions[base]->cell_count()));
  bool any = false;
  for (const auto& loc : base_locs) {
    if (loc.sector.data_crc_ok) {
      continue;
    }
    const auto it = copies.find(loc.sector.r);
    if (it == copies.end() || it->second.size() < 2) {
      continue;
    }
    const auto& b0 = loc.sector.data;
    for (int j = 0; j < loc.sector.size_bytes(); ++j) {
      const int cell_base = loc.data_start_cell + j * 16;
      if (cell_base + 16 > revolutions[base]->cell_count()) {
        break;
      }
      const auto at = static_cast<std::size_t>(j);
      const std::uint8_t v0 = at < b0.size() ? b0[at] : 0;
      bool differs = false;
      for (const auto& c : it->second) {
        if ((at < c.size() ? c[at] : 0) != v0) {
          differs = true;
          break;
        }
      }
      if (differs) {
        for (int k = 0; k < 16; ++k) {
          weak[static_cast<std::size_t>(cell_base + k)] = true;
        }
        any = true;
      }
    }
  }
  if (!any) {
    return {};
  }
  std::vector<std::uint8_t> mask((weak.size() + 7) >> 3);
  for (std::size_t i = 0; i < weak.size(); ++i) {
    if (weak[i]) {
      mask[i >> 3] |= static_cast<std::uint8_t>(1 << (i & 7));
    }
  }
  return mask;
}

void collapse_duplicate_flux_tracks(FluxDisk& disk) {
  constexpr int kFewest = 78; // a dump may stop short of the 80th cylinder, or go a few past it
  constexpr int kMost = 84;
  constexpr int kFewestTracks = 20; // that are read, for their numbers to say anything
  if (disk.cylinders() < kFewest || disk.cylinders() > kMost) {
    return;
  }
  // The track numbers in the good headers of a track, MFM or FM.
  const auto numbers = [&disk](int cylinder, int side) {
    std::vector<int> out;
    const auto track = disk.track(cylinder, side);
    if (!track) {
      return out;
    }
    WeakBitRng rng;
    for (const auto& sector : mfm_format::decode_sectors(*track, rng)) {
      if (sector.id_crc_ok) {
        out.push_back(sector.c);
      }
    }
    if (out.empty()) {
      for (const auto& loc : fm_format::decode_sector_locations(*track, rng)) {
        if (loc.sector.id_crc_ok) {
          out.push_back(loc.sector.c);
        }
      }
    }
    return out;
  };
  int read = 0;
  for (int cylinder = 0; cylinder < disk.cylinders(); ++cylinder) {
    for (int side = 0; side < disk.sides(); ++side) {
      const auto found = numbers(cylinder, side);
      // between two tracks the head may read either of them
      const int own = cylinder / 2, next = own + cylinder % 2;
      if (std::ranges::any_of(found, [&](int number) { return number != own && number != next; })) {
        return;
      }
      read += cylinder % 2 == 0 && !found.empty() ? 1 : 0;
    }
  }
  if (read >= kFewestTracks) {
    disk.keep_every_second_cylinder();
  }
}

std::size_t best_revolution(std::span<const std::shared_ptr<const MfmTrack>> revolutions) {
  std::size_t best = revolutions.size();
  int best_good = -1;
  for (std::size_t i = 0; i < revolutions.size(); ++i) {
    const auto& track = revolutions[i];
    if (!track) {
      continue;
    }
    WeakBitRng rng;
    int good = 0;
    const auto mfm = mfm_format::decode_sector_locations(*track, rng);
    if (!mfm.empty()) {
      for (const auto& loc : mfm) {
        if (loc.sector.id_crc_ok && loc.sector.data_crc_ok) {
          ++good;
        }
      }
    } else {
      const auto fm = fm_format::decode_sector_locations(*track, rng);
      if (!fm.empty()) {
        for (const auto& loc : fm) {
          if (loc.sector.id_crc_ok && loc.sector.data_crc_ok) {
            ++good;
          }
        }
      } else {
        for (const auto& loc : amiga_format::decode_sector_locations(*track)) {
          if (loc.sector.id_crc_ok && loc.sector.data_crc_ok) {
            ++good;
          }
        }
      }
    }
    if (good > best_good) {
      best_good = good;
      best = i;
    }
  }
  return best;
}

bool is_flux_stream_set(std::span<const std::uint8_t> d) {
  return d.size() > kSetMagic.size() && std::equal(kSetMagic.begin(), kSetMagic.end(), d.begin());
}

std::vector<std::string> with_flux_extensions(std::vector<std::string> own) {
  for (const auto extension : kFluxExtensions) {
    if (std::ranges::find(own, extension) == own.end()) {
      own.emplace_back(extension);
    }
  }
  return own;
}

bool is_flux_image(std::span<const std::uint8_t> d) {
  return d.size() >= 8 && (is_hfe(d) || is_hfe_v3(d) || is_hxc_mfm(d) || is_scp(d) || is_mfi(d) || is_ipf(d) || is_ct_raw(d) ||
                           is_flux_stream_set(d) || is_kryoflux_stream(d) || is_hxc_stream(d));
}

std::vector<std::uint8_t> pack_flux_stream_set(std::vector<FluxStreamTrack> tracks) {
  std::ranges::stable_sort(tracks, [](const FluxStreamTrack& a, const FluxStreamTrack& b) {
    return a.cylinder != b.cylinder ? a.cylinder < b.cylinder : a.side < b.side;
  });
  std::vector<std::uint8_t> out(kSetMagic.begin(), kSetMagic.end());
  out.push_back(1);
  for (const auto& t : tracks) {
    const auto n = static_cast<std::uint32_t>(t.data.size());
    out.push_back(static_cast<std::uint8_t>(t.cylinder));
    out.push_back(static_cast<std::uint8_t>(t.side));
    for (int i = 0; i < 4; ++i) {
      out.push_back(static_cast<std::uint8_t>(n >> (8 * i)));
    }
    out.insert(out.end(), t.data.begin(), t.data.end());
  }
  return out;
}

FluxDisk flux_from_stream_set(std::span<const std::uint8_t> d) {
  FluxDisk disk;
  std::size_t p = kSetMagic.size() + 1;
  while (p + 6 <= d.size()) {
    const int cyl = d[p];
    const int side = d[p + 1];
    const std::size_t len = static_cast<std::uint32_t>(d[p + 2] | (d[p + 3] << 8) | (d[p + 4] << 16)) |
                            (static_cast<std::uint32_t>(d[p + 5]) << 24);
    p += 6;
    if (p + len > d.size()) {
      break;
    }
    const auto data = d.subspan(p, len);
    p += len;
    auto track = is_hxc_stream(data) ? decode_hxc_stream_track(data) : decode_kryoflux_track(data);
    if (track) {
      disk.set_track(cyl, side, std::move(track));
    }
  }
  return disk;
}

bool parse_flux_stream_name(std::string_view file_name, std::span<const std::uint8_t> data, int& cylinder, int& side) {
  std::string name(file_name);
  std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (const auto slash = name.find_last_of("/\\"); slash != std::string::npos) {
    name.erase(0, slash + 1);
  }
  std::string_view rest;
  if (name.ends_with(".raw") && is_kryoflux_stream(data)) {
    rest = std::string_view(name).substr(0, name.size() - 4);
  } else if (name.ends_with(".hxcstream") && is_hxc_stream(data)) {
    rest = std::string_view(name).substr(0, name.size() - 10);
  } else {
    return false;
  }
  // "...track" NN ".S", NN one to three digits; or two after any other name
  if (rest.size() < 3 || rest[rest.size() - 2] != '.' || (rest.back() != '0' && rest.back() != '1')) {
    return false;
  }
  side = rest.back() - '0';
  rest.remove_suffix(2);
  std::size_t digits = 0;
  while (digits < rest.size() && digits < 4 && std::isdigit(static_cast<unsigned char>(rest[rest.size() - 1 - digits]))) {
    ++digits;
  }
  if (digits < 1 || digits > 3 || !rest.substr(0, rest.size() - digits).ends_with("track")) {
    if (digits < 2) {
      return false;
    }
    digits = 2;
  }
  cylinder = std::stoi(std::string(rest.substr(rest.size() - digits)));
  return true;
}

std::optional<std::vector<std::uint8_t>> merge_flux_streams(std::span<const emu::NamedFile> files) {
  std::vector<FluxStreamTrack> tracks;
  for (const auto& file : files) {
    int cylinder = 0;
    int side = 0;
    if (parse_flux_stream_name(file.name, file.data, cylinder, side)) {
      tracks.push_back({cylinder, side, {file.data.begin(), file.data.end()}});
    }
  }
  if (tracks.empty()) {
    return std::nullopt;
  }
  return pack_flux_stream_set(std::move(tracks));
}

std::vector<std::uint8_t> weak_runs(const std::vector<std::uint8_t>& cells, int count) {
  constexpr int kLongestQuiet = 5;
  const auto cell = [&](int i) { return (cells[static_cast<std::size_t>(i >> 3)] & (1 << (i & 7))) != 0; };
  int first = 0;
  while (first < count && !cell(first)) {
    ++first;
  }
  std::vector<std::uint8_t> weak;
  if (first == count) {
    return weak;
  }
  // Walk the ring once from a transition, so a run across the index is seen whole.
  int run = 0;
  for (int step = 1; step <= count; ++step) {
    const int i = (first + step) % count;
    if (!cell(i)) {
      ++run;
      continue;
    }
    if (run > kLongestQuiet) {
      weak.resize(cells.size());
      for (int k = 1; k <= run; ++k) {
        const int at = (i - k + count) % count;
        weak[static_cast<std::size_t>(at >> 3)] |= static_cast<std::uint8_t>(1 << (at & 7));
      }
    }
    run = 0;
  }
  return weak;
}

} // namespace vitrine::devices

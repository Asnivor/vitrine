// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/volume/source.h"

#include "devices/storage/floppy/media/amiga_format.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "devices/storage/floppy/media/fm_format.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <stdexcept>
#include <tuple>

namespace vitrine::media {

std::vector<std::uint8_t> Source::bytes(std::uint64_t offset, std::size_t count) const {
  std::vector<std::uint8_t> out(count);
  (void)read(offset, out);
  return out;
}

bool MemorySource::read(std::uint64_t offset, std::span<std::uint8_t> out) const {
  std::ranges::fill(out, std::uint8_t{0});
  if (offset > data_.size()) {
    return false;
  }
  const auto have = std::min<std::uint64_t>(out.size(), data_.size() - offset);
  std::copy_n(data_.begin() + static_cast<std::ptrdiff_t>(offset), have, out.begin());
  if (have < out.size()) {
    return false;
  }
  return std::ranges::none_of(
      bad_, [&](const Range& r) { return r.offset < offset + out.size() && offset < r.offset + r.length; });
}

FileSource::FileSource(const std::filesystem::path& path) : file_(path, std::ios::binary) {
  std::error_code error;
  size_ = std::filesystem::file_size(path, error);
  if (!file_ || error) {
    throw std::runtime_error("the file can't be read");
  }
}

bool FileSource::read(std::uint64_t offset, std::span<std::uint8_t> out) const {
  std::ranges::fill(out, std::uint8_t{0});
  if (offset > size_) {
    return false;
  }
  const auto have = std::min<std::uint64_t>(out.size(), size_ - offset);
  std::uint64_t done = 0;
  while (done < have) {
    const std::uint64_t at = offset + done, number = at / kPage, within = at % kPage;
    auto page = pages_.find(number);
    if (page == pages_.end()) {
      if (pages_.size() >= kPages) {
        pages_.clear();
      }
      std::vector<std::uint8_t> fresh(std::min<std::uint64_t>(kPage, size_ - number * kPage));
      file_.clear();
      file_.seekg(static_cast<std::streamoff>(number * kPage));
      file_.read(reinterpret_cast<char*>(fresh.data()), static_cast<std::streamsize>(fresh.size()));
      if (static_cast<std::size_t>(file_.gcount()) != fresh.size()) {
        return false;
      }
      page = pages_.emplace(number, std::move(fresh)).first;
    }
    const auto part = std::min<std::uint64_t>(have - done, page->second.size() - within);
    std::copy_n(page->second.begin() + static_cast<std::ptrdiff_t>(within), part,
                out.begin() + static_cast<std::ptrdiff_t>(done));
    done += part;
  }
  return have == out.size();
}

bool PartSource::read(std::uint64_t offset, std::span<std::uint8_t> out) const {
  if (offset > size_ || out.size() > size_ - offset) {
    std::ranges::fill(out, std::uint8_t{0});
    if (offset < size_) {
      (void)whole_->read(offset_ + offset, out.first(static_cast<std::size_t>(size_ - offset)));
    }
    return false;
  }
  return whole_->read(offset_ + offset, out);
}

std::uint64_t SideSource::size() const {
  const auto whole = whole_->size(), pair = 2 * track_, rest = whole % pair;
  const auto own = side_ == 0 ? std::min(rest, track_) : rest - std::min(rest, track_);
  return whole / pair * track_ + own;
}

bool SideSource::read(std::uint64_t offset, std::span<std::uint8_t> out) const {
  bool good = true;
  while (!out.empty()) {
    const auto within = offset % track_;
    const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(out.size(), track_ - within));
    const auto from = (offset / track_ * 2 + static_cast<std::uint64_t>(side_)) * track_ + within;
    good = whole_->read(from, out.first(count)) && good;
    offset += count;
    out = out.subspan(count);
  }
  return good;
}

namespace {
constexpr std::uint64_t kGeometrySector = 512;
}

std::uint64_t GeometrySource::size() const {
  const auto tracks = whole_->size() / (image_.sides * image_.sectors * kGeometrySector);
  return tracks * system_.sides * system_.sectors * kGeometrySector;
}

std::uint64_t GeometrySource::place(std::uint64_t offset) const {
  const auto sector = offset / kGeometrySector;
  const auto side = sector / system_.sectors % system_.sides;
  const auto cylinder = sector / (system_.sectors * system_.sides);
  return ((cylinder * image_.sides + side) * image_.sectors + sector % system_.sectors) * kGeometrySector +
         offset % kGeometrySector;
}

bool GeometrySource::read(std::uint64_t offset, std::span<std::uint8_t> out) const {
  bool good = true;
  while (!out.empty()) {
    const auto rest = kGeometrySector - offset % kGeometrySector;
    const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(out.size(), rest));
    good = whole_->read(place(offset), out.first(count)) && good;
    offset += count;
    out = out.subspan(count);
  }
  return good;
}

std::uint64_t GeometrySource::where(std::uint64_t offset) const { return whole_->where(place(offset)); }

std::shared_ptr<const Source> open_fat_geometry(const std::shared_ptr<const Source>& disk) {
  constexpr std::uint64_t kFewest = 78, kMost = 86; // cylinders
  const auto boot = disk->bytes(0, kGeometrySector);
  const auto at = [&boot](std::size_t offset) { return boot[offset] + boot[offset + 1] * 256U; };
  const GeometrySource::Geometry system{at(26), at(24)};
  if (boot.size() != kGeometrySector || at(11) != kGeometrySector || boot[16] != 2 || system.sides < 1 ||
      system.sides > 2 || system.sectors < 9 || system.sectors > 11 || disk->size() % kGeometrySector != 0) {
    return nullptr;
  }
  const auto fits = [sectors = disk->size() / kGeometrySector](const GeometrySource::Geometry& g) {
    const auto cylinder = g.sides * g.sectors;
    return sectors % cylinder == 0 && sectors / cylinder >= kFewest && sectors / cylinder <= kMost;
  };
  if (fits(system)) {
    return nullptr;
  }
  for (const std::uint64_t sides : {2, 1}) {
    for (const std::uint64_t sectors : {9, 10, 11}) {
      // a second side, or a sector, that the image hasn't got is nowhere to be read
      if (const GeometrySource::Geometry image{sides, sectors};
          fits(image) && sides >= system.sides && sectors >= system.sectors) {
        return std::make_shared<GeometrySource>(disk, image, system);
      }
    }
  }
  return nullptr;
}

bool AppleOrderSource::read(std::uint64_t offset, std::span<std::uint8_t> out) const {
  bool good = true;
  while (!out.empty()) {
    const auto within = offset % 256, sector = offset / 256 % 16;
    const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(out.size(), 256 - within));
    const auto from = sector == 0 || sector == 15 ? sector : 15 - sector;
    good = whole_->read((offset / 4096 * 16 + from) * 256 + within, out.first(count)) && good;
    offset += count;
    out = out.subspan(count);
  }
  return good;
}

std::uint64_t PartSource::where(std::uint64_t offset) const { return whole_->where(offset_ + offset); }

std::uint64_t SideSource::where(std::uint64_t offset) const {
  return whole_->where((offset / track_ * 2 + static_cast<std::uint64_t>(side_)) * track_ + offset % track_);
}

std::uint64_t AppleOrderSource::where(std::uint64_t offset) const {
  const auto sector = offset / 256 % 16;
  const auto from = sector == 0 || sector == 15 ? sector : 15 - sector;
  return whole_->where((offset / 4096 * 16 + from) * 256 + offset % 256);
}

// Every Amiga disk is 80 cylinders of two sides, whatever a protection adds outside them or leaves unreadable within.
constexpr FluxLayout amiga_layout(int sectors) { return {80, 2, sectors > 11 ? 22 : 11, 512, 0, 0}; }

FluxImage flat_image(const devices::FluxDisk& disk) {
  struct Track {
    int cylinder, side;
    std::vector<devices::DecodedSector> sectors;
    bool amiga = false;
  };
  std::vector<Track> tracks;
  std::map<std::tuple<int, int, int>, int> shapes; // sectors, size, first number: how many tracks are so
  devices::WeakBitRng rng(1);
  for (int c = 0; c < disk.cylinders(); ++c) {
    for (int s = 0; s < disk.sides(); ++s) {
      const auto track = disk.track(c, s);
      if (track == nullptr) {
        continue;
      }
      auto sectors = devices::mfm_format::decode_sectors(*track, rng);
      // A track may have both densities. The fewer are often what is left of an older format: they come second.
      std::vector<devices::DecodedSector> single;
      for (auto& found : devices::fm_format::decode_sector_locations(*track, rng)) {
        single.push_back(std::move(found.sector));
      }
      if (single.size() > sectors.size()) {
        std::swap(single, sectors);
      }
      sectors.insert(sectors.end(), std::make_move_iterator(single.begin()), std::make_move_iterator(single.end()));
      std::erase_if(sectors, [](const auto& x) { return !x.id_crc_ok; });
      auto own = devices::amiga_format::decode_sector_locations(*track);
      std::erase_if(own, [](const auto& x) { return !x.sector.id_crc_ok; });
      const bool amiga = own.size() > sectors.size();
      if (amiga) {
        sectors.clear();
        for (auto& found : own) {
          sectors.push_back(std::move(found.sector));
        }
      }
      if (sectors.empty()) {
        continue;
      }
      int first = 255;
      for (const auto& x : sectors) {
        first = std::min<int>(first, x.r);
      }
      ++shapes[{static_cast<int>(sectors.size()), sectors.front().size_bytes(), first}];
      tracks.push_back({c, s, std::move(sectors), amiga});
    }
  }
  if (tracks.empty()) {
    return {};
  }
  const auto usual = std::ranges::max_element(shapes, {}, [](const auto& x) { return x.second; })->first;
  FluxLayout layout;
  std::tie(layout.sectors, layout.sector_size, layout.first_sector) = usual;
  for (const auto& t : tracks) {
    layout.cylinders = std::max(layout.cylinders, t.cylinder + 1);
    layout.sides = std::max(layout.sides, t.side + 1);
  }
  // A few disks carry both an Amiga's tracks and a PC's or an ST's: the kind most tracks are of is the disk.
  const auto amiga_tracks = static_cast<std::size_t>(std::ranges::count_if(tracks, &Track::amiga));
  const bool amiga = amiga_tracks * 2 > tracks.size();
  if (amiga) {
    layout = amiga_layout(layout.sectors);
  }
  const auto size = static_cast<std::size_t>(layout.sector_size);
  const auto total = static_cast<std::size_t>(layout.cylinders) * static_cast<std::size_t>(layout.sides) *
                     static_cast<std::size_t>(layout.sectors);
  std::vector<std::uint8_t> image(total * size);
  std::vector<bool> good(total);
  for (const auto& t : tracks) {
    if (t.amiga != amiga || t.cylinder >= layout.cylinders || t.side >= layout.sides) {
      continue;
    }
    for (const auto& x : t.sectors) {
      const int n = x.r - layout.first_sector;
      if (n < 0 || n >= layout.sectors || x.size_bytes() != layout.sector_size || !x.has_data) {
        ++layout.odd_sectors;
        continue;
      }
      const auto at = static_cast<std::size_t>((t.cylinder * layout.sides + t.side) * layout.sectors + n);
      if (good[at]) {
        continue; // a second copy: the first good one stands
      }
      std::copy_n(x.data.begin(), std::min(size, x.data.size()),
                  image.begin() + static_cast<std::ptrdiff_t>(at * size));
      good[at] = x.data_crc_ok && x.data.size() >= size;
    }
  }
  std::vector<Range> bad;
  for (std::size_t i = 0; i < total; ++i) {
    if (!good[i]) {
      if (!bad.empty() && bad.back().offset + bad.back().length == i * size) {
        bad.back().length += size;
      } else {
        bad.push_back({i * size, size});
      }
    }
  }
  return {std::make_shared<MemorySource>(std::move(image), std::move(bad)), layout};
}

} // namespace vitrine::media

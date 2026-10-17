// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/filesystems/cpm/cpm_volume.h"

#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <map>
#include <set>

namespace vitrine::devices {

namespace {

std::string field(const std::vector<std::uint8_t>& e, std::size_t from, std::size_t count) {
  std::string s;
  for (std::size_t i = from; i < from + count; ++i) {
    s += static_cast<char>(e[i] & 0x7F);
  }
  while (!s.empty() && s.back() == ' ') {
    s.pop_back();
  }
  return s;
}

} // namespace

std::optional<CpmVolume> CpmVolume::open(FluxDisk* disk) {
  if (disk == nullptr) {
    return std::nullopt;
  }
  const auto track = disk->track(0, 0);
  if (!track) {
    return std::nullopt;
  }
  WeakBitRng rng{0};
  const auto sectors = mfm_format::decode_sectors(*track, rng);
  if (sectors.empty()) {
    return std::nullopt;
  }
  int first = 0x100;
  for (const auto& s : sectors) {
    first = std::min<int>(first, s.r);
  }
  switch (first) {
  case 0x91: return CpmVolume(disk, 10, 0x91, 0, 2048, 128, 200);  // ParaDOS 80: 80 tracks of 10, 2K blocks
  case 0xC1: return CpmVolume(disk, 9, 0xC1, 0, 1024, 64, 180);    // AMSDOS data
  case 0x41: return CpmVolume(disk, 9, 0x41, 2, 1024, 64, 171);    // AMSDOS system: two reserved tracks
  case 0x01: return CpmVolume(disk, 8, 0x01, 1, 1024, 64, 156);    // IBM (CP/M-86 single sided)
  default: return std::nullopt;
  }
}

std::optional<std::vector<std::uint8_t>> CpmVolume::read_sector(int track, int id) const {
  const auto t = disk_->track(track, 0);
  if (!t) {
    return std::nullopt;
  }
  WeakBitRng rng{0};
  for (auto& s : mfm_format::decode_sectors(*t, rng)) {
    if (s.r == id && s.has_data) {
      return std::move(s.data);
    }
  }
  return std::nullopt;
}

bool CpmVolume::write_sector(int track, int id, const std::vector<std::uint8_t>& data) {
  const auto t = disk_->track(track, 0);
  if (!t) {
    return false;
  }
  WeakBitRng rng{0};
  auto sectors = mfm_format::to_track_sectors(*t, rng);
  const auto it = std::find_if(sectors.begin(), sectors.end(), [&](const TrackSector& s) { return s.r == id; });
  if (it == sectors.end()) {
    return false;
  }
  std::vector<std::uint8_t> bytes(static_cast<std::size_t>(it->size_bytes()), 0);
  std::copy_n(data.begin(), std::min(data.size(), bytes.size()), bytes.begin());
  it->data = std::move(bytes);
  it->data_crc_error = false;
  it->deleted = false;
  it->weak_copies.clear();
  disk_->write_track(track, 0, mfm_format::build_standard_track(sectors));
  return true;
}

std::optional<std::vector<std::uint8_t>> CpmVolume::logical_sector(int n) const {
  return read_sector(reserved_tracks_ + n / sectors_per_track_, first_id_ + n % sectors_per_track_);
}

std::vector<std::uint8_t> CpmVolume::block(int b) const {
  const int per = block_size_ / 512;
  std::vector<std::uint8_t> out(static_cast<std::size_t>(block_size_), 0);
  for (int i = 0; i < per; ++i) {
    if (const auto s = logical_sector(b * per + i)) {
      std::copy_n(s->begin(), std::min<std::size_t>(512, s->size()), out.begin() + i * 512);
    }
  }
  return out;
}

std::vector<std::vector<std::uint8_t>> CpmVolume::directory() const {
  std::vector<std::vector<std::uint8_t>> out;
  for (int i = 0; i < dir_entries_; ++i) {
    const auto sector = logical_sector(i * 32 / 512);
    if (!sector || sector->size() < 512) {
      break;
    }
    const auto at = static_cast<std::size_t>(i * 32 % 512);
    out.emplace_back(sector->begin() + static_cast<std::ptrdiff_t>(at), sector->begin() + static_cast<std::ptrdiff_t>(at + 32));
  }
  return out;
}

int CpmVolume::records(const std::vector<std::uint8_t>& e) const {
  const int mask = block_size_ * 16 / 16384 - 1;  // the extent bits a directory entry's EX holds within it
  return (e[12] & mask) * 128 + e[15];
}

std::vector<CpmVolume::Entry> CpmVolume::list() const {
  std::map<std::pair<std::string, std::string>, Entry> files;
  for (const auto& e : directory()) {
    if (e[0] > 15 || (e[10] & 0x80) != 0) {
      continue;
    }
    const auto name = field(e, 1, 8), ext = field(e, 9, 3);
    if (name.empty()) {
      continue;
    }
    auto [it, fresh] = files.try_emplace({name, ext});
    if (fresh) {
      it->second.name = name;
      it->second.ext = ext;
      it->second.read_only = (e[9] & 0x80) != 0;
    }
    it->second.size += records(e) * 128;
  }
  std::vector<Entry> out;
  for (auto& [key, entry] : files) {
    out.push_back(std::move(entry));
  }
  return out;
}

std::optional<std::vector<std::uint8_t>> CpmVolume::read_file(const std::string& name) const {
  const auto dot = name.find('.');
  const std::string n = name.substr(0, dot), x = dot == std::string::npos ? "" : name.substr(dot + 1);
  std::vector<std::vector<std::uint8_t>> extents;
  for (auto& e : directory()) {
    if (e[0] <= 15 && field(e, 1, 8) == n && field(e, 9, 3) == x) {
      extents.push_back(std::move(e));
    }
  }
  if (extents.empty()) {
    return std::nullopt;
  }
  std::stable_sort(extents.begin(), extents.end(),
                   [](const auto& a, const auto& b) { return a[14] * 32 + a[12] < b[14] * 32 + b[12]; });
  std::vector<std::uint8_t> data;
  int length = 0;
  for (const auto& e : extents) {
    for (std::size_t i = 16; i < 32; ++i) {
      if (e[i] != 0) {
        const auto b = block(e[i]);
        data.insert(data.end(), b.begin(), b.end());
      }
    }
    length += records(e) * 128;
  }
  data.resize(std::min<std::size_t>(data.size(), static_cast<std::size_t>(length)));
  return data;
}

int CpmVolume::free_kilobytes() const {
  std::set<int> used;
  const int dir_blocks = (dir_entries_ * 32 + block_size_ - 1) / block_size_;
  for (int b = 0; b < dir_blocks; ++b) {
    used.insert(b);
  }
  for (const auto& e : directory()) {
    if (e[0] > 15) {
      continue;
    }
    for (std::size_t i = 16; i < 32; ++i) {
      if (e[i] != 0) {
        used.insert(e[i]);
      }
    }
  }
  return (blocks_ - static_cast<int>(used.size())) * block_size_ / 1024;
}

} // namespace vitrine::devices

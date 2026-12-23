// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Written from the facts in Simon Owen's deepthought/dti.txt; no code from its extract.py was used.

#include "devices/storage/floppy/formats/dti/dti.h"

#include <algorithm>
#include <stdexcept>
#include <string>

namespace vitrine::devices {

namespace {

constexpr std::size_t kHeaderSize = 8;
constexpr std::size_t kTrackHeaderSize = 3;
constexpr std::uint16_t kMinTracks = 1;

std::uint16_t read_u16(std::span<const std::uint8_t> data, std::size_t pos) {
  return static_cast<std::uint16_t>(data[pos] | (data[pos + 1] << 8));
}

void write_u16(std::vector<std::uint8_t>& out, std::uint16_t value) {
  out.push_back(static_cast<std::uint8_t>(value & 0xFF));
  out.push_back(static_cast<std::uint8_t>(value >> 8));
}

} // namespace

const DtiTrack* DtiImage::find(int cylinder, int side) const {
  if (cylinder < 0 || side < 0 || cylinder >= tracks_per_side || side >= sides) {
    return nullptr;
  }
  const auto index = static_cast<std::size_t>(side) * tracks_per_side + static_cast<std::size_t>(cylinder);
  return index < tracks.size() ? &tracks[index] : nullptr;
}

DtiTrack* DtiImage::find(int cylinder, int side) {
  if (cylinder < 0 || side < 0 || cylinder >= tracks_per_side || side >= sides) {
    return nullptr;
  }
  const auto index = static_cast<std::size_t>(side) * tracks_per_side + static_cast<std::size_t>(cylinder);
  return index < tracks.size() ? &tracks[index] : nullptr;
}

bool is_dti(std::span<const std::uint8_t> data) {
  return data.size() >= 4 && data[0] == 'H' && data[1] == '2' && data[2] == 'G' && data[3] == '2';
}

DtiImage read_dti(std::span<const std::uint8_t> data) {
  if (!is_dti(data)) {
    throw std::runtime_error("Not a Deep Thought .dti image: it does not start with H2G2");
  }
  if (data.size() < kHeaderSize) {
    throw std::runtime_error("The .dti image ends in its header");
  }
  DtiImage image;
  image.tracks_per_side = data[4];
  image.sides = data[5];
  image.track_block_size = read_u16(data, 6);
  if (image.tracks_per_side < kMinTracks) {
    throw std::runtime_error("The .dti image declares no tracks");
  }
  if (image.sides != 1 && image.sides != 2) {
    throw std::runtime_error("The .dti image declares " + std::to_string(image.sides) + " disk sides");
  }
  if (image.track_block_size < kTrackHeaderSize) {
    throw std::runtime_error("The .dti image's track block size is too small");
  }
  const std::size_t count = static_cast<std::size_t>(image.tracks_per_side) * image.sides;
  const std::size_t block = image.track_block_size;
  // The track block size may include the three-byte track header or be the data area after it; choose by
  // the file's size (the two differ by three bytes per track).
  const std::size_t total_with_header = kHeaderSize + count * block;
  const std::size_t total_data_area = kHeaderSize + count * (kTrackHeaderSize + block);
  bool header_in_block = true;
  std::size_t data_capacity = block - kTrackHeaderSize;
  if (data.size() == total_with_header) {
    header_in_block = true;
    data_capacity = block - kTrackHeaderSize;
  } else if (data.size() == total_data_area) {
    header_in_block = false;
    data_capacity = block;
  } else {
    throw std::runtime_error("The .dti image is " + std::to_string(data.size()) + " bytes; " +
                             std::to_string(image.tracks_per_side) + " tracks on " + std::to_string(image.sides) +
                             " side(s) of " + std::to_string(block) + "-byte blocks needs " +
                             std::to_string(total_with_header) + " bytes");
  }
  image.tracks.resize(count);
  std::size_t pos = kHeaderSize;
  for (std::size_t i = 0; i < count; ++i) {
    const std::size_t block_start = pos;
    DtiTrack& track = image.tracks[i];
    track.flags = data[block_start];
    const std::size_t used = read_u16(data, block_start + 1);
    if (used > data_capacity) {
      throw std::runtime_error("The .dti image's track " + std::to_string(i) + " claims " + std::to_string(used) +
                               " bytes, more than its " + std::to_string(data_capacity) + "-byte block holds");
    }
    track.data.assign(data.begin() + static_cast<std::ptrdiff_t>(block_start + kTrackHeaderSize),
                      data.begin() + static_cast<std::ptrdiff_t>(block_start + kTrackHeaderSize + used));
    pos += header_in_block ? block : (kTrackHeaderSize + block);
  }
  return image;
}

std::vector<std::uint8_t> write_dti(const DtiImage& image) {
  const std::size_t count = static_cast<std::size_t>(image.tracks_per_side) * image.sides;
  if (image.tracks.size() != count) {
    throw std::runtime_error("The Deep Thought disk image's track count does not match its geometry");
  }
  if (image.track_block_size < kTrackHeaderSize) {
    throw std::runtime_error("The Deep Thought disk image's track block size is too small");
  }
  const std::size_t data_capacity = image.track_block_size - kTrackHeaderSize;
  for (const auto& track : image.tracks) {
    if (track.data.size() > data_capacity) {
      throw std::runtime_error("A Deep Thought track holds more bytes than the image's track block");
    }
  }
  std::vector<std::uint8_t> out;
  out.reserve(kHeaderSize + count * image.track_block_size);
  out.insert(out.end(), {'H', '2', 'G', '2'});
  out.push_back(image.tracks_per_side);
  out.push_back(image.sides);
  write_u16(out, image.track_block_size);
  for (const auto& track : image.tracks) {
    out.push_back(track.flags);
    write_u16(out, static_cast<std::uint16_t>(track.data.size()));
    out.insert(out.end(), track.data.begin(), track.data.end());
    out.insert(out.end(), data_capacity - track.data.size(), std::uint8_t{0});
  }
  return out;
}

DtiImage blank_dti(std::uint8_t tracks_per_side, std::uint8_t sides, std::uint16_t track_block_size) {
  DtiImage image;
  image.tracks_per_side = tracks_per_side;
  image.sides = sides;
  image.track_block_size = track_block_size;
  image.tracks.resize(static_cast<std::size_t>(tracks_per_side) * sides);
  return image;
}

std::span<const std::uint8_t> dti_block_data(const DtiTrack& track) {
  // Find the header as the DOS does: skip bytes until the first FF sync, run through the FFs and require 2A.
  const auto& data = track.data;
  std::size_t pos = 0;
  while (pos < data.size()) {
    if (data[pos] != 0xFF) {
      ++pos;
      continue;
    }
    while (pos < data.size() && data[pos] == 0xFF) {
      ++pos;
    }
    if (pos < data.size() && data[pos] == 0x2A) {
      return std::span<const std::uint8_t>(data).subspan(pos + 1);
    }
  }
  return {};
}

std::optional<DtiCatalogue> dti_catalogue(const DtiImage& image) {
  for (int cylinder = 0; cylinder < 2; ++cylinder) {
    const DtiTrack* track = image.find(cylinder, 0);
    if (track == nullptr) {
      continue;
    }
    const auto block = dti_block_data(*track);
    if (block.empty()) {
      continue;
    }
    DtiCatalogue catalogue;
    catalogue.tracks = block[0];
    if (catalogue.tracks < 2 || block.size() < static_cast<std::size_t>(1 + catalogue.tracks)) {
      continue;
    }
    catalogue.block_length = read_u16(block, 1);
    const std::size_t usage_count = static_cast<std::size_t>(catalogue.tracks - 2);
    catalogue.track_files.assign(block.begin() + 3, block.begin() + 3 + static_cast<std::ptrdiff_t>(usage_count));
    for (const std::uint8_t used : catalogue.track_files) {
      if (used == 0) {
        catalogue.free_bytes += catalogue.block_length;
      }
    }
    std::size_t pos = static_cast<std::size_t>(catalogue.tracks + 1);
    int number = 0;
    while (pos < block.size()) {
      const std::size_t name_length = block[pos];
      if (name_length == 0) {
        break;
      }
      if (pos + 1 + name_length + 4 > block.size()) {
        break;
      }
      DtiFile file;
      ++number;
      file.number = number;
      file.name.assign(reinterpret_cast<const char*>(block.data() + pos + 1), name_length);
      file.length = read_u16(block, pos + 1 + name_length);
      file.address = read_u16(block, pos + 1 + name_length + 2);
      catalogue.files.push_back(std::move(file));
      pos += 1 + name_length + 4;
    }
    return catalogue;
  }
  return std::nullopt;
}

} // namespace vitrine::devices

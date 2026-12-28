// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/atarist/st.h"

#include "devices/storage/floppy/formats/atarist/stx.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <algorithm>

namespace vitrine::devices {
namespace {
constexpr int kSectorBytes = 512;
constexpr int kDimHeader = 32;
constexpr int kDimMagic = 0x4242;
constexpr int kMsaMagic = 0x0e0f;
constexpr int kRun = 0xe5;
constexpr int kHighDensity = 18; // sectors a track on a 1.44 MB disc, for the Mega STE

int take_word(std::span<const std::uint8_t>& data) {
  if (data.size() < 2) {
    throw DiskFormatError("The MSA image ends during a track.");
  }
  const int value = data[0] * 256 + data[1];
  data = data.subspan(2);
  return value;
}

DiskGeometry geometry(int cylinders, int heads, int sectors) {
  if (cylinders < 1 || cylinders > 86 || heads < 1 || heads > 2 || sectors < 8 ||
      (sectors > 11 && sectors != kHighDensity)) {
    throw DiskFormatError("Unsupported Atari ST disc geometry.");
  }
  return {cylinders, heads, sectors, kSectorBytes, 1, sectors <= 9 ? 78 : sectors == 10 ? 24 : sectors == 11 ? 1 : 108};
}

DiskGeometry raw_geometry(std::span<const std::uint8_t> data) {
  const auto bytes = data.size();
  // Boot loaders often replace or leave a stale FAT parameter block.
  // Xenon 2's TOSEC image reports one head despite its 160 track sides.
  for (int heads : {2, 1}) {
    for (int sectors : {9, 10, 11, 8, kHighDensity}) {
      const int stride = heads * sectors * kSectorBytes;
      const auto cylinders = bytes / stride;
      if (bytes % stride == 0 && cylinders >= 80 && cylinders <= 86) {
        return geometry(static_cast<int>(cylinders), heads, sectors);
      }
    }
  }
  // fewer cylinders than a whole disc has: by the parameter block, when it fits (the NICCC demo has 77)
  if (data.size() > 28) {
    const int sectors = data[24];
    const int heads = data[26];
    if (sectors >= 8 && sectors <= kHighDensity && (heads == 1 || heads == 2) &&
        bytes % (static_cast<std::size_t>(sectors) * heads * kSectorBytes) == 0) {
      return geometry(static_cast<int>(bytes / (static_cast<std::size_t>(sectors) * heads * kSectorBytes)), heads,
                      sectors);
    }
  }
  // the same without a parameter block to go by (Return to Genesis, 79 tracks of ten sectors on one side)
  constexpr std::size_t kFewest = 77;
  for (int heads : {2, 1}) {
    for (int sectors : {9, 10, 11}) {
      const auto stride = static_cast<std::size_t>(heads) * static_cast<std::size_t>(sectors) * kSectorBytes;
      if (bytes % stride == 0 && bytes / stride >= kFewest && bytes / stride < 80) {
        return geometry(static_cast<int>(bytes / stride), heads, sectors);
      }
    }
  }
  throw DiskFormatError("The image size does not match an Atari ST disc.");
}

StImage unpack_msa(std::span<const std::uint8_t> data) {
  const int sectors = take_word(data);
  const int heads = take_word(data) + 1;
  const int first = take_word(data);
  const int last = take_word(data);
  const auto layout = geometry(last + 1, heads, sectors);
  if (first > last) {
    throw DiskFormatError("The MSA cylinder range is reversed.");
  }
  const std::size_t stride = sectors * kSectorBytes;
  std::vector<std::uint8_t> raw(first * heads * stride);
  for (int track = first * heads; track < (last + 1) * heads; ++track) {
    const auto length = static_cast<std::size_t>(take_word(data));
    if (length > stride || length > data.size()) {
      throw DiskFormatError("The MSA track length is invalid.");
    }
    auto encoded = data.first(length);
    data = data.subspan(length);
    if (length == stride) {
      raw.insert(raw.end(), encoded.begin(), encoded.end());
      continue;
    }
    const auto limit = raw.size() + stride;
    while (!encoded.empty()) {
      auto value = encoded.front();
      encoded = encoded.subspan(1);
      int count = 1;
      if (value == kRun) {
        if (encoded.empty()) {
          throw DiskFormatError("The MSA run is incomplete.");
        }
        value = encoded.front();
        encoded = encoded.subspan(1);
        count = take_word(encoded);
      }
      if (count == 0 || raw.size() + count > limit) {
        throw DiskFormatError("The MSA run is outside its track.");
      }
      raw.insert(raw.end(), count, value);
    }
    if (raw.size() != limit) {
      throw DiskFormatError("The MSA track is incomplete.");
    }
  }
  return {flux_from_raw_sectors(raw, layout), layout, "msa"};
}
} // namespace

std::vector<std::uint8_t> st_program_disc(std::span<const std::uint8_t> program, bool high_density) {
  // Standard double-sided 720K BPB. Two five-sector FATs, 112 root
  // entries and two sectors per cluster. Cluster 2 holds AUTO itself.
  // The same layout serves 1.44 MB, with twice the sectors to a track.
  constexpr unsigned kCluster = 2 * kSectorBytes;
  constexpr unsigned kRoot = 11 * kSectorBytes;
  constexpr unsigned kDirectory = 18 * kSectorBytes;
  constexpr unsigned kProgram = kDirectory + kCluster;
  const unsigned capacity = 80 * 2 * (high_density ? 18 : 9) * kSectorBytes;
  constexpr std::uint8_t kBpb[] = {0, 2, 2, 1, 0, 2, 112, 0, 160, 5, 249, 5, 0, 9, 0, 2, 0};
  if (program.size() < 28 || program.size() > capacity - kProgram || program[0] != 0x60 || program[1] != 0x1a) {
    throw DiskFormatError(high_density ? "Expected an Atari TOS program that fits a 1.44 MB floppy."
                                       : "Expected an Atari TOS program that fits a 720 KB floppy.");
  }
  std::vector<std::uint8_t> disc(capacity);
  std::ranges::copy(kBpb, disc.begin() + 11);
  if (high_density) {
    disc[19] = 2880 & 0xff;
    disc[20] = 2880 >> 8;
    disc[21] = 0xf0;
    disc[24] = 18;
  }
  const auto length = static_cast<unsigned>(program.size());
  const unsigned last = 2 + (length + kCluster - 1) / kCluster;
  for (const unsigned fat : {512u, 3072u}) {
    disc[fat] = disc[21];
    disc[fat + 1] = 0xff;
    disc[fat + 2] = 0xff;
    for (unsigned cluster = 2; cluster <= last; ++cluster) {
      const unsigned next = cluster == 2 || cluster == last ? 0xfff : cluster + 1;
      const unsigned pos = fat + cluster * 3 / 2;
      const unsigned entry = (cluster & 1) == 0 ? next : next << 4;
      disc[pos] |= static_cast<std::uint8_t>(entry);
      disc[pos + 1] |= static_cast<std::uint8_t>(entry >> 8);
    }
  }
  const auto entry = [&](unsigned pos, std::string_view name, int cluster, unsigned size) {
    std::ranges::copy(name, disc.begin() + pos);
    disc[pos + 11] = size == 0 ? 0x10 : 0x20;
    disc[pos + 26] = static_cast<std::uint8_t>(cluster);
    for (int i = 0; i < 4; ++i) {
      disc[pos + 28 + i] = static_cast<std::uint8_t>(size >> (8 * i));
    }
  };
  entry(kRoot, "AUTO       ", 2, 0);
  entry(kDirectory, ".          ", 2, 0);
  entry(kDirectory + 32, "..         ", 0, 0);
  entry(kDirectory + 64, "START   PRG", 3, length);
  std::ranges::copy(program, disc.begin() + kProgram);
  return disc;
}

StImage load_st(std::span<const std::uint8_t> data) {
  if (data.size() >= 4 && data[0] == 'R' && data[1] == 'S' && data[2] == 'Y' && data[3] == 0) {
    return {load_stx(data), {}, {}};
  }
  if (is_flux_image(data)) {
    return {load_disk_image(data), {}, {}};
  }
  if (data.size() < 2) {
    throw DiskFormatError("The disc image is empty.");
  }
  const int magic = data[0] * 256 + data[1];
  if (magic == kMsaMagic) {
    return unpack_msa(data.subspan(2));
  }
  const bool dim = magic == kDimMagic && data.size() % kSectorBytes == kDimHeader;
  if (dim) {
    data = data.subspan(kDimHeader);
  }
  const auto layout = raw_geometry(data);
  return {flux_from_raw_sectors(data, layout), layout, dim ? "" : "st"};
}

std::vector<std::uint8_t> write_st(const StImage& image) {
  const auto& layout = image.geometry;
  const bool msa = image.extension == "msa";
  if (!msa && image.extension != "st") {
    throw DiskFormatError("This image cannot be saved as sectors.");
  }
  std::vector<std::uint8_t> result;
  const auto word = [&](int value) {
    result.push_back(static_cast<std::uint8_t>(value >> 8));
    result.push_back(static_cast<std::uint8_t>(value));
  };
  if (msa) {
    word(kMsaMagic);
    word(layout.sectors_per_track);
    word(layout.heads - 1);
    word(0);
    word(layout.cylinders - 1);
  }
  WeakBitRng rng;
  for (int track = 0; track < layout.cylinders * layout.heads; ++track) {
    const auto flux = image.disk.track(track / layout.heads, track % layout.heads);
    if (!flux) {
      throw DiskFormatError("A track is missing.");
    }
    const int size = layout.sectors_per_track * kSectorBytes;
    if (msa) {
      word(size);
    }
    const auto offset = result.size();
    result.resize(offset + size);
    int found = 0;
    for (const auto& sector : mfm_format::decode_sectors(*flux, rng)) {
      if (sector.r > 0 && sector.r <= layout.sectors_per_track && sector.data.size() == kSectorBytes &&
          sector.has_data && sector.id_crc_ok && sector.data_crc_ok) {
        std::copy(sector.data.begin(), sector.data.end(), result.begin() + offset + (sector.r - 1) * kSectorBytes);
        found |= 1 << (sector.r - 1);
      }
    }
    if (found != (1 << layout.sectors_per_track) - 1) {
      throw DiskFormatError("A sector image cannot preserve this damaged track.");
    }
  }
  return result;
}
} // namespace vitrine::devices

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/amiga/amiga_media.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>

namespace vitrine::cores::amiga {

std::vector<std::uint8_t> eadf_from_flux(const devices::FluxDisk& disk) {
  constexpr int kBlankBytes = 12668; // a DD track's length in vAmiga, for tracks missing from the image
  const int tracks = std::clamp(disk.cylinders() * 2, 160, 168);
  std::vector<std::vector<std::uint8_t>> bits(static_cast<std::size_t>(tracks));
  std::vector<std::uint32_t> counts(static_cast<std::size_t>(tracks));
  for (int index = 0; index < tracks; ++index) {
    auto& out = bits[static_cast<std::size_t>(index)];
    const auto track = disk.track(index / 2, index % 2);
    if (!track || track->cell_count() == 0) {
      // An unformatted track (an IPF's "noise" density) reads as noise, as vAmiga fills its own blank tracks; a fixed
      // seed per track keeps it the same on every run and platform. Some loaders check that such a track holds no
      // sectors, or no regular pattern.
      devices::WeakBitRng noise(0x414D4947'41000000ull + static_cast<std::uint64_t>(index));
      out.resize(kBlankBytes);
      for (auto& byte : out) {
        byte = static_cast<std::uint8_t>(noise.next(256));
      }
      counts[static_cast<std::size_t>(index)] = kBlankBytes * 8;
      continue;
    }
    const int cells = track->cell_count();
    out.assign(static_cast<std::size_t>((cells + 15) / 16 * 2), 0); // stored lengths are even
    for (int cell = 0; cell < cells; ++cell) {
      if (track->cell(cell)) {
        out[static_cast<std::size_t>(cell >> 3)] |= static_cast<std::uint8_t>(0x80 >> (cell & 7));
      }
    }
    counts[static_cast<std::size_t>(index)] = static_cast<std::uint32_t>(cells);
  }
  std::vector<std::uint8_t> image{'U', 'A', 'E', '-', '1', 'A', 'D', 'F', 0, 0};
  const auto put16 = [&](std::uint32_t value) {
    image.push_back(static_cast<std::uint8_t>(value >> 8));
    image.push_back(static_cast<std::uint8_t>(value));
  };
  const auto put32 = [&](std::uint32_t value) {
    put16(value >> 16);
    put16(value & 0xFFFF);
  };
  put16(static_cast<std::uint32_t>(tracks));
  for (int index = 0; index < tracks; ++index) {
    put16(0);
    put16(1);
    put32(static_cast<std::uint32_t>(bits[static_cast<std::size_t>(index)].size()));
    put32(counts[static_cast<std::size_t>(index)]);
  }
  for (const auto& track : bits) {
    image.insert(image.end(), track.begin(), track.end());
  }
  return image;
}

namespace {

constexpr std::string_view kCdBundleMagic = "VTRCDIM1";

std::string lower_name(std::string_view name) {
  std::string out(name);
  std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

// The name without its folders, compared without case: a cue sheet names its files as they sit beside it.
std::string base_name(std::string_view name) {
  const auto slash = name.find_last_of("/\\");
  return lower_name(slash == std::string_view::npos ? name : name.substr(slash + 1));
}

void put_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
  for (int i = 0; i < 4; ++i) {
    out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
  }
}

std::uint32_t get_u32(std::span<const std::uint8_t> data, std::size_t at) {
  return at + 4 > data.size() ? 0
                              : std::uint32_t{data[at]} | (std::uint32_t{data[at + 1]} << 8) |
                                    (std::uint32_t{data[at + 2]} << 16) | (std::uint32_t{data[at + 3]} << 24);
}

} // namespace

std::optional<std::vector<std::uint8_t>> cd_bundle_from_files(std::span<const emu::NamedFile> files) {
  const bool has_cue = std::ranges::any_of(files, [](const emu::NamedFile& f) {
    const std::string name = lower_name(f.name);
    return name.size() > 4 && name.ends_with(".cue");
  });
  if (!has_cue) {
    return std::nullopt;
  }
  std::vector<std::uint8_t> out(kCdBundleMagic.begin(), kCdBundleMagic.end());
  std::vector<const emu::NamedFile*> kept;
  for (const emu::NamedFile& file : files) {
    if (!file.name.empty() && file.name.back() != '/') {
      kept.push_back(&file);
    }
  }
  put_u32(out, static_cast<std::uint32_t>(kept.size()));
  for (const emu::NamedFile* file : kept) {
    put_u32(out, static_cast<std::uint32_t>(file->name.size()));
    out.insert(out.end(), file->name.begin(), file->name.end());
    put_u32(out, static_cast<std::uint32_t>(file->data.size()));
    out.insert(out.end(), file->data.begin(), file->data.end());
  }
  return out;
}

std::shared_ptr<const devices::optical::CdImage> cd_from_image(std::span<const std::uint8_t> image) {
  using devices::optical::CdImage;
  const bool bundle = image.size() >= kCdBundleMagic.size() &&
                      std::memcmp(image.data(), kCdBundleMagic.data(), kCdBundleMagic.size()) == 0;
  if (!bundle && CdImage::is_chd(image)) {
    return std::make_shared<const CdImage>(CdImage::from_chd(std::vector<std::uint8_t>(image.begin(), image.end())));
  }
  if (!bundle) {
    // a cue sheet on its own is text naming files that aren't here
    const std::string head(image.begin(),
                           image.begin() + static_cast<std::ptrdiff_t>(std::min<std::size_t>(image.size(), 512)));
    if (lower_name(head).find("file") != std::string::npos && lower_name(head).find("track") != std::string::npos) {
      throw std::runtime_error("A cue sheet needs its files: open it from its folder, or a zip with them all");
    }
    return std::make_shared<const CdImage>(CdImage::from_iso(std::vector<std::uint8_t>(image.begin(), image.end())));
  }
  std::map<std::string, std::span<const std::uint8_t>> files;
  std::string cue;
  std::size_t at = kCdBundleMagic.size();
  const std::uint32_t count = get_u32(image, at);
  at += 4;
  for (std::uint32_t i = 0; i < count; ++i) {
    const std::uint32_t name_size = get_u32(image, at);
    at += 4;
    const std::string name(reinterpret_cast<const char*>(image.data() + at),
                           std::min<std::size_t>(name_size, image.size() - at));
    at += name_size;
    const std::uint32_t size = get_u32(image, at);
    at += 4;
    if (at + size > image.size()) {
      throw std::runtime_error("The CD image is cut short");
    }
    const auto data = image.subspan(at, size);
    at += size;
    if (cue.empty() && lower_name(name).ends_with(".cue")) {
      cue.assign(data.begin(), data.end());
    } else {
      files[base_name(name)] = data;
    }
  }
  return std::make_shared<const CdImage>(
      CdImage::from_cue(cue, [&](std::string_view name) -> std::optional<std::vector<std::uint8_t>> {
        const auto it = files.find(base_name(name));
        if (it == files.end()) {
          return std::nullopt;
        }
        return std::vector<std::uint8_t>(it->second.begin(), it->second.end());
      }));
}

} // namespace vitrine::cores::amiga

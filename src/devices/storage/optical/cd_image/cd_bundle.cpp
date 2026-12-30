// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/optical/cd_image/cd_bundle.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>

namespace vitrine::devices::optical {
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

std::optional<std::vector<std::uint8_t>> cd_bundle_from_files(std::span<const emu::NamedFile> files, bool subcode) {
  const bool has_cue = std::ranges::any_of(files, [](const emu::NamedFile& f) {
    const std::string name = lower_name(f.name);
    return name.size() > 4 && name.ends_with(".cue");
  });
  if (!has_cue) {
    if (!subcode) {
      return std::nullopt;
    }
    std::string stem;
    for (const auto& file : files) {
      const auto name = base_name(file.name);
      if (name.ends_with(".chd") || name.ends_with(".iso")) {
        if (!stem.empty()) {
          return std::nullopt;
        }
        stem = name.substr(0, name.size() - 4);
      }
    }
    if (stem.empty() || !std::ranges::any_of(files, [&](const auto& file) {
          const auto name = base_name(file.name);
          return name == stem + ".sbi" || name == stem + ".lsd";
        })) {
      return std::nullopt;
    }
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

std::shared_ptr<const CdImage> cd_from_image(std::span<const std::uint8_t> image, bool subcode) {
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
    // whole sectors, as a CD writer's program saves them: one data track
    constexpr std::array<std::uint8_t, 12> kSync{0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0};
    if (image.size() % kRawSectorBytes == 0 && image.size() > kRawSectorBytes &&
        std::ranges::equal(image.first(kSync.size()), kSync)) {
      constexpr std::size_t kModeAt = 15;
      const std::string cue = std::string("FILE \"disc\" BINARY\nTRACK 01 MODE") + (image[kModeAt] == 2 ? "2" : "1") +
                              "/2352\nINDEX 01 00:00:00\n";
      return std::make_shared<const CdImage>(CdImage::from_cue(
          cue, [&](std::string_view) { return std::optional(std::vector<std::uint8_t>(image.begin(), image.end())); }));
    }
    return std::make_shared<const CdImage>(CdImage::from_iso(std::vector<std::uint8_t>(image.begin(), image.end())));
  }
  std::map<std::string, std::span<const std::uint8_t>> files;
  std::string cue;
  std::string stem;
  std::span<const std::uint8_t> disc;
  std::size_t at = kCdBundleMagic.size();
  const std::uint32_t count = get_u32(image, at);
  at += 4;
  if (at > image.size() || count > (image.size() - at) / 8) {
    throw std::runtime_error("The CD bundle has a damaged file table");
  }
  for (std::uint32_t i = 0; i < count; ++i) {
    if (at + 4 > image.size()) {
      throw std::runtime_error("The CD bundle has a damaged file table");
    }
    const std::uint32_t name_size = get_u32(image, at);
    at += 4;
    if (name_size > image.size() - at) {
      throw std::runtime_error("The CD image is cut short");
    }
    const std::string name(reinterpret_cast<const char*>(image.data() + at), static_cast<std::size_t>(name_size));
    at += name_size;
    if (at + 4 > image.size()) {
      throw std::runtime_error("The CD bundle has a damaged file table");
    }
    const std::uint32_t size = get_u32(image, at);
    at += 4;
    if (at + size > image.size()) {
      throw std::runtime_error("The CD image is cut short");
    }
    const auto data = image.subspan(at, size);
    at += size;
    if (cue.empty() && lower_name(name).ends_with(".cue")) {
      cue.assign(data.begin(), data.end());
      stem = base_name(name);
    } else {
      const auto key = base_name(name);
      files[key] = data;
      if (subcode && cue.empty() && (key.ends_with(".iso") || key.ends_with(".chd"))) {
        stem = key;
        disc = data;
      }
    }
  }
  const auto source = [&](std::string_view name) -> std::optional<std::vector<std::uint8_t>> {
    const auto it = files.find(base_name(name));
    if (it == files.end()) {
      return std::nullopt;
    }
    return std::vector<std::uint8_t>(it->second.begin(), it->second.end());
  };
  auto result = cue.empty() && !disc.empty() ? std::make_shared<CdImage>(*cd_from_image(disc))
                                              : std::make_shared<CdImage>(CdImage::from_cue(cue, source));
  if (subcode && stem.size() > 4) {
    stem.resize(stem.size() - 4);
    for (const auto* suffix : {".sbi", ".lsd"}) {
      const auto it = files.find(stem + suffix);
      if (it != files.end()) {
        result->load_subcode(it->second, it->first.ends_with(".sbi"));
        break;
      }
    }
  }
  return result;
}

} // namespace vitrine::devices::optical

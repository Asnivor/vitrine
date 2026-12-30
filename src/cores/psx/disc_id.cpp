// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/psx/disc_id.h"

#include "devices/storage/optical/cd_image/cd_image.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace vitrine::cores::psx {
namespace {

using Sector = std::array<std::uint8_t, devices::optical::kDataSectorBytes>;

constexpr std::int32_t kVolumeSector = 16;
constexpr std::size_t kRootRecord = 156; // in the volume descriptor
constexpr std::size_t kCreated = 813;    // "YYYYMMDDHHMMSScc" and the time zone
constexpr std::int32_t kDirectorySectors = 8;

std::string_view text(const Sector& sector, std::size_t at, std::size_t size) {
  return {reinterpret_cast<const char*>(sector.data()) + at, size};
}

std::int32_t extent(const Sector& sector, std::size_t record) {
  return static_cast<std::int32_t>(sector[record + 2] | (sector[record + 3] << 8) | (sector[record + 4] << 16));
}

bool digits(std::string_view part) {
  return std::ranges::all_of(part, [](unsigned char c) { return std::isdigit(c) != 0; });
}

// "BOOT = cdrom:\SLES_029.65;1" names the disc's serial, SLES-02965. Metal Gear Solid has it in small letters.
std::string serial_in(std::string_view config) {
  constexpr std::size_t kSize = 11;
  for (std::size_t i = 0; i + kSize <= config.size(); ++i) {
    std::string name(config.substr(i, kSize));
    std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    if (name[0] == 'S' && (name[4] == '_' || name[4] == '-') && name[8] == '.' && digits(name.substr(5, 3)) &&
        digits(name.substr(9)) &&
        std::ranges::all_of(name.substr(0, 4), [](unsigned char c) { return std::isupper(c) != 0; })) {
      return name.substr(0, 4) + "-" + name.substr(5, 3) + name.substr(9);
    }
  }
  return {};
}

} // namespace

DiscId disc_id(const devices::optical::CdImage& disc) {
  DiscId id;
  Sector volume{};
  if (!disc.read_data(kVolumeSector, volume) || text(volume, 1, 5) != "CD001") {
    return id;
  }
  if (const auto date = text(volume, kCreated, 8); digits(date)) {
    id.date = date;
  }
  const auto root = extent(volume, kRootRecord);
  Sector sector{};
  for (std::int32_t i = 0; i < kDirectorySectors && disc.read_data(root + i, sector); ++i) {
    for (std::size_t at = 0; at + 33 < sector.size() && sector[at] > 33;) {
      const std::size_t record = at;
      const std::size_t name_size = sector[record + 32];
      at += sector[record];
      if (record + 33 + name_size > sector.size()) {
        break;
      }
      if (text(sector, record + 33, name_size).starts_with("SYSTEM.CNF")) {
        if (Sector config{}; disc.read_data(extent(sector, record), config)) {
          id.serial = serial_in(text(config, 0, config.size()));
        }
        return id;
      }
    }
  }
  return id;
}

} // namespace vitrine::cores::psx

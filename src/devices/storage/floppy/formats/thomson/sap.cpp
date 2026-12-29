// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:AJR
// Derived from: MAME @ db241df3f0 src/lib/formats/sap_dsk.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/thomson/sap.h"

#include <algorithm>
#include <stdexcept>
#include <string_view>

namespace vitrine::devices {
namespace {
constexpr std::string_view kSignature = "SYSTEME D'ARCHIVAGE PUKALL S.A.P. (c) Alexandre PUKALL Avril 1998";
constexpr int kDouble = 1, kShort = 2, kTwoSides = 0x80;
constexpr std::size_t kSectors = 16;
} // namespace

bool is_sap(std::span<const std::uint8_t> image) {
  return image.size() >= kSapHeader && std::equal(kSignature.begin(), kSignature.end(), image.begin() + 1,
                                                  [](char a, std::uint8_t b) { return static_cast<std::uint8_t>(a) == b; });
}

// The reflected CCITT polynomial, four bits at a time.
std::uint16_t sap_checksum(std::uint16_t crc, std::uint8_t byte) {
  for (const int shift : {0, 4}) {
    crc = static_cast<std::uint16_t>((crc >> 4) ^ (0x1081 * ((crc ^ (byte >> shift)) & 15)));
  }
  return crc;
}

SapSectors read_sap(std::span<const std::uint8_t> image) {
  if (!is_sap(image)) {
    throw std::runtime_error("this isn't a SAP archive");
  }
  const int flags = image[0];
  SapSectors out;
  out.sector_size = (flags & kDouble) != 0 ? 256 : 128;
  const std::size_t tracks = ((flags & kShort) != 0 ? 40u : 80u) * ((flags & kTwoSides) != 0 ? 2u : 1u);
  const std::size_t record = out.sector_size + 6;
  if (image.size() < kSapHeader + tracks * kSectors * record) {
    throw std::runtime_error("this SAP archive is cut short");
  }
  out.bytes.resize(tracks * kSectors * out.sector_size);
  for (std::size_t n = 0; n < tracks * kSectors; ++n) {
    const auto sector = image.subspan(kSapHeader + n * record, record);
    // by the number it gives itself, as a controller would find it
    const std::size_t number = sector[3] >= 1 && sector[3] <= kSectors ? sector[3] - 1u : n % kSectors;
    const auto to = (n / kSectors * kSectors + number) * out.sector_size;
    std::uint16_t crc = 0xFFFF;
    for (std::size_t i = 0; i < 4; ++i) {
      crc = sap_checksum(crc, sector[i]);
    }
    for (std::size_t i = 0; i < out.sector_size; ++i) {
      const auto value = static_cast<std::uint8_t>(sector[4 + i] ^ kSapMask);
      out.bytes[to + i] = value;
      crc = sap_checksum(crc, value);
    }
    if (crc != (sector[record - 2] << 8 | sector[record - 1])) {
      out.bad.push_back(to);
    }
  }
  return out;
}

} // namespace vitrine::devices

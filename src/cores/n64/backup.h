// SPDX-License-Identifier: ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ e4500a5579214f1236e09016e2267b181cdbb859 mia/medium/nintendo-64.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <string_view>

namespace vitrine::cores::n64 {

enum class Backup { None, Eeprom4, Eeprom16, Sram32, Sram96, Flash, Sram128 };

inline bool mx29l1100(std::span<const std::uint8_t> rom) {
  if (rom.size() < 64) {
    return false;
  }
  const std::string_view id(reinterpret_cast<const char*>(rom.data() + 0x3b), 3);
  static constexpr std::string_view kIds[]{"NAF", "NCC", "NCK", "NJF", "NM6", "NPF", "NPN", "NZS"};
  return std::ranges::binary_search(kIds, id);
}

inline Backup backup_type(std::span<const std::uint8_t> rom) {
  if (rom.size() < 64) {
    return Backup::None;
  }
  const std::string_view id(reinterpret_cast<const char*>(rom.data() + 0x3b), 3);
  const bool japan = rom[0x3e] == 'J';
  const auto revision = rom[0x3f];
  if (id.substr(1) == "ED") {
    const unsigned type = revision >> 4;
    return type <= 6 ? static_cast<Backup>(type) : Backup::None;
  }
  if (id == "NK4") {
    return japan && revision < 2 ? Backup::Sram32 : Backup::Eeprom16;
  }
  if (japan) {
    if (id == "ND3" || id == "ND4") {
      return Backup::Eeprom16;
    }
    if (id == "NDK" || id == "NWT") {
      return Backup::Eeprom4;
    }
    if (id == "N3H") {
      return Backup::Sram32;
    }
  }
  static constexpr std::string_view kEeprom4[] = {
      "CLB", "NAB", "NAD", "NAG", "NB6", "NBC", "NBD", "NBH", "NBK", "NBM", "NBN", "NBV", "NCG",
      "NCH", "NCR", "NCT", "NCU", "NCX", "NDQ", "NDR", "NDU", "NDY", "NEA", "NER", "NF2", "NFG",
      "NFH", "NFW", "NFX", "NFY", "NGE", "NGL", "NGU", "NGV", "NHA", "NHF", "NHP", "NIC", "NIJ",
      "NIR", "NJK", "NJM", "NK2", "NKA", "NKI", "NKT", "NLB", "NLL", "NLR", "NMG", "NMI", "NML",
      "NMO", "NMR", "NMS", "NMU", "NMW", "NMZ", "NN6", "NNA", "NOS", "NP2", "NPG", "NPT", "NPW",
      "NPY", "NRA", "NRC", "NRS", "NS3", "NS6", "NSA", "NSC", "NSM", "NSN", "NSS", "NSU", "NSV",
      "NSW", "NT6", "NTB", "NTC", "NTJ", "NTM", "NTN", "NTP", "NTR", "NTW", "NTX", "NVL", "NVY",
      "NWC", "NWQ", "NWR", "NWU", "NXO", "NYK"};
  if (std::ranges::binary_search(kEeprom4, id)) {
    return Backup::Eeprom4;
  }
  static constexpr std::string_view kEeprom16[] = {
      "N3D", "NB7", "NCW", "NCZ", "ND2", "ND6", "NDO", "NEP", "NEV", "NFU", "NGC", "NGT", "NIM",
      "NM8", "NMV", "NMX", "NNB", "NPD", "NPP", "NR7", "NRZ", "NUB", "NYS"};
  if (std::ranges::binary_search(kEeprom16, id)) {
    return Backup::Eeprom16;
  }
  static constexpr std::string_view kSram32[] = {
      "CFZ", "CPS", "CZL", "NA2", "NAL", "NB5", "NFZ", "NG6", "NGP", "NHY", "NIB", "NJ5", "NJG",
      "NKG", "NMF", "NOB", "NP4", "NP6", "NPA", "NPE", "NPM", "NPS", "NRE", "NRI", "NS4", "NSI",
      "NT3", "NTE", "NUM", "NUT", "NVB", "NVP", "NW2", "NWL", "NWX", "NYW", "NZL"};
  if (std::ranges::binary_search(kSram32, id)) {
    return Backup::Sram32;
  }
  if (id == "CDZ") {
    return Backup::Sram96;
  }
  static constexpr std::string_view kFlash[] = {
      "CP2", "NAF", "NCC", "NCK", "NCV", "NDA", "NDP", "NJF", "NKJ", "NM6", "NMQ", "NP3", "NPF",
      "NPN", "NPO", "NRH", "NSQ", "NT9", "NW4", "NZS"};
  if (std::ranges::binary_search(kFlash, id)) {
    return Backup::Flash;
  }
  return Backup::None;
}

} // namespace vitrine::cores::n64

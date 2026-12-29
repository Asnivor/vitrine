// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/osi/osi.cpp (the ROM identities, chips and SHA-1s of the sb2m600b and uk101 sets)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace vitrine::cores::osi {

enum class Model { Superboard, Challenger, Uk101 };

inline Model model_of(std::string_view value) {
  if (value == "Challenger 1P" || value == "Challenger 1P Series 2") {
    return Model::Challenger;
  }
  if (value == "UK101" || value == "Compukit UK101") {
    return Model::Uk101;
  }
  return Model::Superboard;
}

struct Rom {
  const char* id;
  const char* file;
  const char* sha1;
  std::size_t size;
  bool required;
};

// The Superboard II/Challenger 1P set (MAME's sb2m600b), then the UK101 set (MAME's uk101).
// The UK101's A800 BASIC chip is the same 2716 as the Superboard II's basus02.u10 (one SHA-1).
inline constexpr Rom kBasus01{"basus01", "sb2m600b_basus01.u9", "b41bf24b4470b6e969d32fe48d604637276f846e", 2048, true};
inline constexpr Rom kBasus02{"basus02", "sb2m600b_basus02.u10", "1397f0dc170c16c8e0c7d02e63099e986e86385b", 2048,
                              true};
inline constexpr Rom kBasus03{"basus03", "sb2m600b_basus03.u11", "f5e8ee93a5e0656657d0cc60ef44e8a24b8b0a80", 2048,
                              false};
inline constexpr Rom kBasic3{"basic3", "sb2m600b_basic3.rom", "11407eb24d1ba7afb889b7677c987e8be1a61aab", 2048, false};
inline constexpr Rom kBasus04{"basus04", "sb2m600b_basus04.u12", "71f210163e4268cba2dd78a97c4d8f5dcebf980e", 2048,
                              true};
inline constexpr Rom kMonde01{"monde01", "sb2m600b_monde01.u13", "4a0241c4015b94c436d0f0f58b3dd9d5207cd847", 2048,
                              true};
inline constexpr Rom kChgsup2{"chgsup2", "sb2m600b_chgsup2.u41", "87c6271497c5b00a974d905766e91bb965180594", 2048,
                              true};
inline constexpr Rom kBasuk01{"basuk01", "uk101_basuk01.ic9", "b2c3d1af0c4f3cead1dbd44aaf5a11680880f772", 2048, true};
inline constexpr Rom kBasuk03{"basuk03", "uk101_basuk03.ic11", "54bd33522a5d1991086eeeff3a4f73c026be45b6", 2048, true};
inline constexpr Rom kBasuk04{"basuk04", "uk101_basuk04.ic12", "dca78be4b98317413376d69119942d692e39575a", 2048, true};
inline constexpr Rom kMonuk02{"monuk02", "uk101_monuk02.ic13", "74f0934014fdf83d33c8d3579e562b53c0683270", 2048, true};
inline constexpr Rom kMonuk02Alt{"monuk02_alt", "uk101_monuk02_alt.ic13", "2bbbcd0ca18103fd68afcf64a7483653b925d83e",
                                 2048, false};
inline constexpr Rom kChguk101{"chguk101", "uk101_chguk101.ic41", "baa66a7a48e4d62282671ef53abfaf450b888b70", 2048,
                               true};

inline constexpr std::array<const Rom*, 13> kRoms{&kBasus01, &kBasus02,    &kBasus03, &kBasic3,  &kBasus04,
                                                  &kMonde01, &kChgsup2,    &kBasuk01, &kBasuk03, &kBasuk04,
                                                  &kMonuk02, &kMonuk02Alt, &kChguk101};

inline std::string firmware_id(const Rom& rom) { return std::string("osi.") + rom.id; }

inline std::vector<std::uint8_t> load_rom(const emu::CoreCreateParams& params, const Rom& rom) {
  auto bytes = params.firmware ? params.firmware(firmware_id(rom)) : std::nullopt;
  if (!bytes || bytes->size() != rom.size) {
    throw std::runtime_error(std::string("The Ohio Scientific core needs ") + rom.file + " (" + firmware_id(rom) +
                             "): see the firmware manager.");
  }
  return std::move(*bytes);
}

} // namespace vitrine::cores::osi

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/psion2/models.h"

#include <stdexcept>
#include <string>

namespace vitrine::cores::psion2 {
namespace {

constexpr std::size_t k4K = 4 * 1024;
constexpr std::size_t k32K = 32 * 1024;
constexpr std::size_t k64K = 64 * 1024;

// The memory of the larger models starts under the ports, where nothing reads it.
constexpr Model kModels[] = {
    {"CM", "Organiser II CM (1986)", "3.3", 8 * 1024, 0x2000, Display::TwoLines},
    {"XP", "Organiser II XP (1986)", "3.1", 16 * 1024, 0x2000, Display::TwoLines},
    {"LA", "Organiser II LA (1986)", "3.6", k32K, 0x0000, Display::TwoLines},
    {"LZ", "Organiser II LZ (1989)", "4.6", k32K, 0x0000, Display::FourLines},
    {"LZ64", "Organiser II LZ64 (1989)", "4.5", k64K, 0x0000, Display::FourLines},
    {"ORG1", "Organiser (1984)", "1", 2 * 1024, 0x4000, Display::OneLine},
};

constexpr Rom kRoms[] = {
    {"CM", "2.4", "Version 2.4, English", "psion2.cm.24",
     "736997f0db9a9ee50d6785636bdc3f8ff1c33c66", k32K},
    {"CM", "2.6", "Version 2.6, English", "psion2.cm.26",
     "e0a3168c96a3f0b37b8698e86574e40597fe3c62", k32K},
    {"CM", "3.3", "Version 3.3, English", "psion2.cm.33",
     "6deea00fe648bddae1d61a22858023bc80277ea0", k32K},
    {"CM", "3.3f", "Version 3.3, French", "psion2.cm.33f",
     "82b96f11a0abfc1931b6022b84733d975ad7ab2b", k32K},
    {"CM", "3.6f", "Version 3.6, French", "psion2.cm.36f",
     "a5ef3bb92190a257cb0e94d58b2c23935436edeb", k32K},
    {"CM", "3.7m", "Version 3.7, eleven languages", "psion2.cm.37m",
     "34a6d9e2bb4941740b8bcf6b9b46a34b0ae0be5a", k64K},
    {"XP", "2.4", "Version 2.4, English", "psion2.xp.24",
     "c3818f3f0865cc235905bd7ef6cba325e44fa076", k32K},
    {"XP", "2.6", "Version 2.6, English", "psion2.xp.26",
     "af72d94ccee1fa1dade8776bdbd39920665a68b7", k32K},
    {"XP", "3.1", "Version 3.1, English", "psion2.xp.31",
     "af5e82f62a149ff0dfa6e60414c928649a2abaaa", k32K},
    {"LA", "3.0hp", "Version 3.0, Hand Held Products", "psion2.la.30hp",
     "c556d53f70bf5ecae756b2ebfc6d954912316bbe", k32K},
    {"LA", "3.3", "Version 3.3, English", "psion2.la.33",
     "e5d4ee6b1cde310a2970ffcc6f29a0ce09b08c46", k32K},
    {"LA", "3.4g", "Version 3.4, German", "psion2.la.34g",
     "dab8bd6a41a5fd509c5ad4b0b0ab80d14f2c421a", k32K},
    {"LA", "3.6", "Version 3.6, English", "psion2.la.36",
     "94f15bd06bd750be70fa4a4ab588237c5a703f65", k32K},
    {"LA", "3.6f", "Version 3.6, French", "psion2.la.36f",
     "98f303273e570e94a1e25a58cf1ffcec0db32165", k32K},
    {"LA", "3.6g", "Version 3.6, German", "psion2.la.36g",
     "81d665ce0fa325996d52004655349162093d60a6", k32K},
    {"LA", "3.7m", "Version 3.7, eleven languages", "psion2.la.37m",
     "c7fbd6c8e47c9b7d5f636e9f56e911b363d6796b", k64K},
    {"LZ", "4.2", "Version 4.2, English, French, German", "psion2.lz.42",
     "ee8315ae872463068d805c6e0b71f62ae8eb65be", k64K},
    {"LZ", "4.4", "Version 4.4, English, French, German", "psion2.lz.44",
     "dde0ba69a4a7f02b610ad6bd69a8b8552b060223", k64K},
    {"LZ", "4.5", "Version 4.5, English, French, German", "psion2.lz.45",
     "cb64152c2418bf730c89999d1b13c1d1ada1f082", k64K},
    {"LZ", "4.5i", "Version 4.5, English, Spanish, Italian", "psion2.lz.45i",
     "39f061c4b94a1371bfe62484828a8ce424d7315c", k64K},
    {"LZ", "4.5s", "Version 4.5, English, Swedish, Danish", "psion2.lz.45s",
     "fcd00864a0cc617e61997240945ea70a8e9fa211", k64K},
    {"LZ", "4.6", "Version 4.6, English, French, German", "psion2.lz.46",
     "cf460c81cadb53eddb7afd8dadecbe8c38ea3fc2", k64K},
    {"LZ", "4.6i", "Version 4.6, English, Spanish, Italian", "psion2.lz.46i",
     "f1821ad179b018d6b22129ef4e8e8b23f452b2f6", k64K},
    {"LZ64", "4.2", "Version 4.2, English, French, German", "psion2.lz64.42",
     "4255bc2abfc6f6cb666c0464a86d4ac98050268e", k64K},
    {"LZ64", "4.3", "Version 4.3, English, French, German", "psion2.lz64.43",
     "46c2da1cfe991c0c1f2486e4aa28388767937ddd", k64K},
    {"LZ64", "4.4", "Version 4.4, English, French, German", "psion2.lz64.44",
     "5a44390f63fc8c1bc94299ab2eb291bc3a5b989a", k64K},
    {"LZ64", "4.5", "Version 4.5, English, French, German", "psion2.lz64.45",
     "43f97549d2060840aa6313d526000530f384a08f", k64K},
    {"LZ64", "4.6a", "Version 4.6a, English, French, German", "psion2.lz64.46a",
     "f1cdd6ef43cd65ef18e148deca0500f0c1ad2f80", k64K},
    {"LZ64", "4.6b", "Version 4.6b, English, French, German", "psion2.lz64.46b",
     "eddd0c3a2881667a1485b0d66f82f8c7792995c2", k64K},
    {"LZ64", "4.6i", "Version 4.6, English, Spanish, Italian", "psion2.lz64.46i",
     "1b4af43657bbd3ecd92f370762bde166047b85e2", k64K},
    {"LZ64", "4.6s", "Version 4.6, English, Swedish, Danish", "psion2.lz64.46s",
     "7f9e2d591d59ecfb0822d7067c2fe59542ea16dd", k64K},
    {"ORG1", "1", "The Organiser I's", "psion2.org1.1",
     "a3320ea8ac3ab9e0039ee16f7c571731adde5869", k4K},
};

} // namespace

std::span<const Model> models() { return kModels; }

const Model& find_model(std::string_view id) {
  for (const Model& model : kModels) {
    if (model.id == id) {
      return model;
    }
  }
  throw std::runtime_error("Psion Organiser: no such model: " + std::string(id));
}

std::span<const Rom> roms() { return kRoms; }

const Rom& find_rom(const Model& model, std::string_view version) {
  const Rom* usual = nullptr;
  for (const Rom& rom : kRoms) {
    if (rom.model != model.id) {
      continue;
    }
    if (rom.version == version) {
      return rom;
    }
    if (rom.version == model.default_rom) {
      usual = &rom;
    }
  }
  if (usual == nullptr) {
    throw std::runtime_error("Psion Organiser: no ROM for the " + std::string(model.id));
  }
  return *usual;
}

} // namespace vitrine::cores::psion2

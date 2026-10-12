// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"

#include "cores/testcore/testcore.h"

#include <array>

namespace vitrine::cores {

// An explicit list rather than self-registration via static initialisers: static libraries
// silently drop object files nothing references, which would make cores vanish from the build.
std::span<const emu::CoreFactory* const> all_cores() {
  static const std::array<const emu::CoreFactory*, 1> kCores = {
      &testcore_factory(),
  };
  return kCores;
}

const emu::CoreFactory* find_core(std::string_view id) {
  for (const auto* factory : all_cores()) {
    if (factory->info().id == id) {
      return factory;
    }
  }
  return nullptr;
}

} // namespace vitrine::cores

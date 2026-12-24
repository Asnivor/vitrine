// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/husky/models.h"

#include <algorithm>
#include <iterator>
#include <stdexcept>
#include <string>

namespace vitrine::cores::husky {
namespace {

constexpr Model kModels[] = {
    {"HUSKY", "Husky", "HC19JUL", 1'000'000, "48"},
    {"HUNTER", "Husky Hunter", "9G06h", 4'000'000, "208"},
    {"HUNTER2", "Husky Hunter 2", "9G08h", 4'000'000, "352"},
};

constexpr std::size_t k8K = 0x2000;
constexpr std::size_t k32K = 0x8000;

constexpr Rom kRoms[] = {
    {"HC19JUL",
     "HUSKY",
     "HC19JUL",
     k8K,
     0,
     {{"husky.hc19jul.0", "7f3d5a581a8f4a7ea6ef1eb93881f64dbb6af65b"},
      {"husky.hc19jul.1", "5a594820753a1389999d5c21dd7c9c01672d92f2"},
      {"husky.hc19jul.2", "fef28f00767cb4d52e56fe7ee993fa92a2c77a1f"},
      {"husky.hc19jul.3", "252d4cdff1ac19c4b1dc2d6dcf13f108d485bd4c"}}},
    {"HS19JUL",
     "HUSKY",
     "HS19JUL",
     k8K,
     0,
     {{"husky.hs19jul.0", "36dff5a25212c19fd8b88fe7288012ba6015fd31"},
      {"husky.hs19jul.1", "fd29ea1d2e9de094d2974bbc0fe47c4f2e99e43f"},
      {"husky.hs19jul.2", "26e79a1382fc051f84c46f6add223ffe46a22036"},
      {"husky.hs19jul.3", "dd445c8af2315e6fe02e7e7a4a0dcc0f22778b7c"}}},
    {"HC03JUN",
     "HUSKY",
     "HC03JUN",
     k8K,
     0,
     {{"husky.hc03jun.0", "5c34da226a93b414fadadc7fa3fadaa2c11bb34a"},
      {"husky.hc03jun.1", "2f51bd07245118d03524684ceb63df97f11bffcb"},
      {"husky.hc03jun.2", "3a7b49ec83e6612ac23149ea1f0ae4ff7a90a258"},
      {"husky.hc03jun.3", "ef2821c9ce1c1375326d80cad3bfc74e75548172"}}},
    {"9G06h",
     "HUNTER",
     "DEMOS 2.2, 9G06h",
     k32K,
     0xB43A,
     {{"husky.hunter.9g06h.0", "917d0d7983ab735b24e36b1e75b948c444105f28"},
      {"husky.hunter.9g06h.1", "734d37505cf4c3c8effc75dedd129311a9b20a38"}}},
    {"9G+",
     "HUNTER",
     "DEMOS 2.2, 9G+",
     k32K,
     0xB43A,
     {{"husky.hunter.9gplus.0", "b0240ecfc95d32e960179af2bfa97fe5b38f7440"},
      {"husky.hunter.9gplus.1", "5debc00037259be0d017c34e54ef4992cd6c0b38"}}},
    {"V08C",
     "HUNTER",
     "DEMOS 2.2, V08C",
     k8K,
     0xB659,
     {{"husky.hunter.v08c.0", "1679e1aa78d822da57f59f1eb5560c96794a199f"},
      {"husky.hunter.v08c.1", "f9a197bfc9e5800910ba71b5c4e8d810320a7a43"},
      {"husky.hunter.v08c.2", "79e49d37ae710790c29bc49e2ec7c9c113a36561"},
      {"husky.hunter.v08c.3", "e3d3364b4083f312031e96b340fbda763b310d28"},
      {"husky.hunter.v08c.4", "7d5d5297ee9db348566b8f717942bde0eb67d058"},
      {"husky.hunter.v08c.5", "b9f3ce9a172ab29672026912e96c4a838cbddb46"}}},
    {"9G08h",
     "HUNTER2",
     "DEMOS 2.21, 9G08h V4",
     k32K,
     0xB70C,
     {{"husky.hunter2.9g08h.0", "b11dbf24faf648596d92b1823e25a8e4fb7f542c"},
      {"husky.hunter2.9g08h.1", "d84f2bbd2e9e052bd161a313c240a67918f774ad"}}},
};

} // namespace

std::span<const Model> models() { return kModels; }
std::span<const Rom> roms() { return kRoms; }

const Model& find_model(std::string_view id) {
  const auto* it =
      std::find_if(std::begin(kModels), std::end(kModels), [&](const Model& model) { return model.id == id; });
  if (it == std::end(kModels)) {
    throw std::runtime_error("Husky: no such model: " + std::string(id));
  }
  return *it;
}

const Rom& find_rom(const Model& model, std::string_view version) {
  const Rom* own = nullptr;
  for (const auto& rom : kRoms) {
    if (rom.model != model.id) {
      continue;
    }
    if (rom.version == version) {
      return rom;
    }
    if (rom.version == model.default_rom) {
      own = &rom;
    }
  }
  if (own == nullptr) {
    throw std::runtime_error("Husky: a model without a system: " + std::string(model.id));
  }
  return *own;
}

} // namespace vitrine::cores::husky

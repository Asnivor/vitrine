// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstddef>
#include <string_view>

namespace vitrine::cores::kaypro {

// What tells the models apart. The first two have the board of 1982, the others that of 1983 and 1984: a faster CPU, a
// CRT controller with a character set of its own and attributes, and the system port made of latches.
struct Model {
  const char* id;
  const char* name;
  const char* rom; // its firmware id
  bool early;
  bool blue_pad;
  int drives;
  int sides;
  bool hard_disk;
  bool clock; // the MM58167, behind a Z80 PIO
};

inline constexpr std::array kModels = {
    Model{"kaypro2", "Kaypro II", "kaypro.rom149c", true, true, 2, 1, false, false},
    Model{"kaypro4", "Kaypro 4", "kaypro.rom232", true, false, 2, 2, false, false},
    Model{"kaypro10", "Kaypro 10", "kaypro.rom188", false, false, 1, 2, true, false},
    Model{"kaypro2x", "Kaypro 2X", "kaypro.rom292a", false, false, 2, 2, false, true},
    Model{"kaypro1", "Kaypro 1", "kaypro.rom478", false, false, 2, 2, false, false},
};

[[nodiscard]] constexpr const Model& find_model(std::string_view id) {
  for (const auto& model : kModels) {
    if (id == model.id) {
      return model;
    }
  }
  return kModels[0];
}

} // namespace vitrine::cores::kaypro

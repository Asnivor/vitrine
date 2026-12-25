// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace vitrine::cores::xerox820 {

enum class Board : std::uint8_t { kBigBoard, k820, k820II };

struct Model {
  const char* id;
  const char* name;
  Board board;
  std::int64_t cpu_hz;
  bool eight_inch; // what its drives are while they are empty
};

inline constexpr std::array kModels = {
    Model{"820", "Xerox 820", Board::k820, 2'500'000, false},
    Model{"820ii", "Xerox 820-II", Board::k820II, 4'000'000, false},
    Model{"bigboard", "Big Board", Board::kBigBoard, 2'500'000, true},
};

[[nodiscard]] constexpr const Model& find_model(std::string_view id) {
  for (const auto& model : kModels) {
    if (id == model.id) {
      return model;
    }
  }
  return kModels[0];
}

} // namespace vitrine::cores::xerox820

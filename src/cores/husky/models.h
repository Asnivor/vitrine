// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <span>
#include <string_view>

namespace vitrine::cores::husky {

struct Model {
  std::string_view id; // the setting's value
  std::string_view label;
  std::string_view default_rom;
  int clock_hz;
  const char* ram; // kilobytes, as sold

  [[nodiscard]] bool first() const { return id == "HUSKY"; }
};

struct Chip {
  const char* firmware = nullptr;
  const char* sha1 = nullptr;
};

// The chips of one version of the system, in the order of their sockets.
struct Rom {
  static constexpr std::size_t kMostChips = 6;

  std::string_view version; // the setting's value
  std::string_view model;
  const char* label;
  std::size_t chip_size;
  std::size_t font; // where the characters' dots are in it: the Hunters' display controller has its own, not dumped
  Chip chips[kMostChips];
};

[[nodiscard]] std::span<const Model> models();
[[nodiscard]] std::span<const Rom> roms();
[[nodiscard]] const Model& find_model(std::string_view id);
// The version, or the model's own if that one is another model's.
[[nodiscard]] const Rom& find_rom(const Model& model, std::string_view version);

} // namespace vitrine::cores::husky

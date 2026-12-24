// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::ut88 {

enum class Model { Ut88, Ut88Board, Micro80, Radio99, Kristall2 };

// A model with a television picture. Everything runs from 16 MHz here.
struct TextModel {
  Model model;
  const char* id;    // the setting's value
  const char* name;  // for messages
  int cpu_divider;   // of the 16 MHz
  int line_dots;     // at 8 MHz
  int rows;          // of characters shown, of the 32 the counters go through
  int visible_lines; // of the 320 in a frame
};
[[nodiscard]] const TextModel* find_text_model(std::string_view id);

// A monitor a model can have.
// How a monitor has a program on tape: its speed, and what follows the bytes.
enum class TapeKind {
  Ut88,      // two zeros, a sync byte and the sum of the bytes
  Ut88Board, // faster, and the sum is only shown
  Micro80,   // a third of the speed, and no sum is looked for
  Radio86,   // as the UT-88's, with the Radio-86RK's sum
  Kristall2, // faster, with a name before the bytes and a sum of its own right after them
};

struct Monitor {
  const char* id;    // the setting's value
  const char* model; // the model it is for
  const char* label;
  const char* firmware;
  std::size_t size;
  const char* sha1;
  TapeKind tape;
};
[[nodiscard]] std::span<const Monitor> monitors();
[[nodiscard]] const Monitor& find_monitor(std::string_view model, std::string_view id);

// The other ROMs.
constexpr const char* kUt88Font = "ut88.font";
constexpr const char* kMicro80Font = "ut88.font_micro80";
constexpr const char* kKristallFont = "ut88.font_kristall2";
constexpr const char* kCalculator = "ut88.calculator";

[[nodiscard]] std::span<const emu::FirmwareRequirement> firmware_list();

// One of the ROMs, or an exception that names it.
[[nodiscard]] std::vector<std::uint8_t> load_firmware(const emu::CoreCreateParams& params, const char* id,
                                                      std::size_t size);

} // namespace vitrine::cores::ut88

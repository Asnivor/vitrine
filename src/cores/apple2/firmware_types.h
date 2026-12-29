// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <string_view>

namespace vitrine::cores::apple2 {

// In order: everything before the IIe is a II+ of a kind, and the IIe's compatibles stand beside it, those with a 65C02
// after the enhanced IIe. The IIc's compatibles come after it, the Laser 128s last.
enum class Model {
  II,
  Plus,
  Ace100,
  Ace1000,
  Unitron,
  IvelUltra,
  Pravetz82,
  Pravetz8M,
  IIe,
  Mpf3,
  Cec1,
  CecE,
  CecG,
  CecM,
  Cec2000,
  Enhanced,
  Tk3000,
  Ace2200,
  IIc,
  IIcPlus,
  Ace500,
  Laser128,
  Laser128Ex,
  Laser128Ex2
};
inline bool is_laser(Model model) { return model >= Model::Laser128; }
// Made as the IIc is, with its ports and a disk drive built in, and no cassette.
inline bool is_compact(Model model) { return model >= Model::IIc; }
// Apple's own two of them.
inline bool is_iic(Model model) { return model == Model::IIc || model == Model::IIcPlus; }
inline bool is_pravetz(Model model) { return model == Model::Pravetz82 || model == Model::Pravetz8M; }
inline bool is_cec(Model model) { return model >= Model::Cec1 && model <= Model::Cec2000; }
// The Franklins with F keys.
inline bool is_late_ace(Model model) { return model == Model::Ace2200 || model == Model::Ace500; }
inline bool is_early_ace(Model model) { return model == Model::Ace100 || model == Model::Ace1000; }
inline bool has_cassette(Model model) {
  return !is_compact(model) && !is_early_ace(model) && model != Model::Ace2200 && model != Model::IvelUltra;
}

struct ModelKey {
  std::string_view key;
  Model model;
};
inline constexpr ModelKey kModelKeys[] = {
    {"II", Model::II},
    {"II+", Model::Plus},
    {"Ace100", Model::Ace100},
    {"Ace1000", Model::Ace1000},
    {"Unitron", Model::Unitron},
    {"IvelUltra", Model::IvelUltra},
    {"Pravetz82", Model::Pravetz82},
    {"Pravetz8M", Model::Pravetz8M},
    {"IIe", Model::IIe},
    {"MPF3", Model::Mpf3},
    {"CEC1", Model::Cec1},
    {"CECE", Model::CecE},
    {"CECG", Model::CecG},
    {"CECM", Model::CecM},
    {"CEC2000", Model::Cec2000},
    {"Enhanced IIe", Model::Enhanced},
    {"TK3000", Model::Tk3000},
    {"Ace2200", Model::Ace2200},
    {"IIc", Model::IIc},
    {"IIc Plus", Model::IIcPlus},
    {"Ace500", Model::Ace500},
    {"Laser128", Model::Laser128},
    {"Laser128EX", Model::Laser128Ex},
    {"Laser128EX2", Model::Laser128Ex2},
};
inline Model model(std::string_view key) {
  const auto* found = std::ranges::find(kModelKeys, key, &ModelKey::key);
  return found != std::end(kModelKeys) ? found->model : Model::Enhanced;
}

struct Rom {
  const char* id;
  const char* file;
  const char* sha1;
  std::size_t size;
};

} // namespace vitrine::cores::apple2

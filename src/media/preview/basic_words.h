// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <string_view>

// The words each machine's BASIC keeps as one byte in a program.
namespace vitrine::media::basic {

struct Words {
  int first;              // the first word's byte
  std::string_view words; // one for each byte from there, between '|'; empty: that byte is none
  [[nodiscard]] std::string_view of(int byte) const;
};

extern const Words kSpectrum;
extern const Words kSam;
extern const Words kCommodore;
extern const Words kBasic7;
extern const Words kBasic7Functions;
extern const Words kBasic4;
extern const Words kBasic10;
extern const Words kBasic10Commands;
extern const Words kBasic10Functions;
extern const Words kApplesoft;
extern const Words kInteger;
extern const Words kBbc;
extern const Words kBbcFunctions;
extern const Words kBbcCommands;
extern const Words kBbcStatements;
extern const Words kMsx;
extern const Words kMsxFunctions;
extern const Words kGw;
extern const Words kGwFunctions;
extern const Words kGwFiles;
extern const Words kGwStatements;
extern const Words kKc85;
extern const Words kKc87;
extern const Words kLocomotive;
extern const Words kLocomotiveFunctions;
extern const Words kDragon;
extern const Words kDragonFunctions;
extern const Words kDragonDos;
extern const Words kColor;
extern const Words kColorFunctions;
extern const Words kOric;
extern const Words kAtari;
extern const Words kAtariOperators;
extern const Words kTrs80;
extern const Words kZx81;
extern const Words kThomson;
extern const Words kThomsonFunctions;

} // namespace vitrine::media::basic

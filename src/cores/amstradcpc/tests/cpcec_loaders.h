// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: CPCEC @ c025aab961 by CNGSOFT (cngsoft.no-ip.org; github.com/cpcitor/cpcec mirror), cpcec.c
//   (z80_tape_fastload) and cpcec-k7.h (fasttape_test), GPL-3.0-or-later

#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>

// The CPC loaders' edge loops CPCEC recognises for its fast tape loading: a pattern of
// <offset, length, bytes...> groups from the address just past the tape's IN (offsets signed; a
// length of 0 ends it), where an offset of -128 instead marks a little-endian word that must point
// at its own end plus the next (signed) byte. The survey (cpc_tape_tests.cpp) names the loops it
// finds by them.
namespace cpcec_loaders {

struct Pattern {
  std::array<int, 32> bytes;
  const char* name;
};

inline const std::array<Pattern, 45> kEdgeLoops = {{
    {{-8, 5, 121, 198, 2, 79, 56, 1, 7, 237, 120, 173, 230, 128, 32, 243}, "AMSTRAD CPC FIRMWARE"},
    {{-15, 5, 4, 200, 62, 244, 219, 1, 8, 230, 4, 238, 4, 192, 62, 245, 219, 1, 5, 169, 230, 128, 40, 236}, "TOPO"},
    {{-5, 12, 4, 200, 217, 237, 120, 217, 31, 169, 230, 64, 40, 244}, "DINAMIC"},
    {{-6, 5, 4, 200, 62, 245, 219, 1, 7, 31, 200, 169, 230, 64, 40, 243}, "ALKATRAZ"},
    {{-4, 8, 28, 200, 237, 120, 230, 128, 186, 202, -128, -10}, "\"LA ABADIA DEL CRIMEN\""},
    {{-6, 5, 4, 200, 62, 245, 219, 1, 6, 169, 230, 128, 216, 40, 244}, "MULTILOAD V1"},
    {{-5, 9, 1, 0, 245, 237, 120, 203, 127, 32, 247}, "OPERA V1+V2 1/2"},
    {{-5, 9, 1, 0, 245, 237, 120, 44, 203, 127, 40, 246}, "OPERA V1+V2 2/2"},
    {{-2, 3, 237, 120, 250, -128, -5}, "OPERA V3 1/2, GREMLIN (GAP)"},
    {{-3, 4, 44, 237, 120, 242, -128, -6}, "OPERA V3 2/2"},
    {{-4, 8, 36, 200, 237, 120, 169, 230, 128, 202, -128, -10}, "UNILODE"},
    {{-6, 11, 36, 200, 6, 245, 237, 120, 169, 230, 128, 40, 245}, "SPEEDLOCK V1+V2+V3"},
    {{-3, 5, 28, 237, 120, 169, 242, -128, -7}, "BLEEPLOAD SINGLE+DOUBLE"},
    {{-3, 5, 44, 237, 120, 169, 242, -128, -7}, "BLEEPLOAD MUSICAL"},
    {{-2, 4, 237, 120, 169, 242, -128, -6}, "BLEEPLOAD GAP"},
    {{-5, 11, 4, 200, 217, 237, 120, 217, 169, 230, 128, 40, 245}, "MIKRO-GEN"},
    {{-7, 10, 4, 200, 217, 6, 245, 237, 120, 217, 169, 242, -128, -12}, "HI-TEC"},
    {{-6, 5, 4, 200, 62, 245, 219, 1, 7, 31, 31, 169, 230, 32, 40, 243}, "ZYDROLOAD"},
    {{-6, 5, 4, 200, 62, 245, 219, 1, 5, 169, 230, 128, 40, 245}, "MINILOAD-CPC"},
    {{-3, 4, 12, 237, 120, 250, -128, -6}, "GREMLIN 1/2"},
    {{-3, 4, 12, 237, 120, 242, -128, -6}, "GREMLIN 2/2"},
    {{-7, 14, 4, 200, 55, 0, 217, 237, 120, 217, 0, 169, 230, 128, 40, 242}, "BINARY DESIGN, CODEMASTERS"},
    {{-7, 13, 4, 200, 217, 6, 245, 237, 120, 217, 169, 230, 128, 40, 243}, "CODEMASTERS 1/3"},
    {{-6, 8, 20, 200, 6, 245, 237, 120, 169, 242, -128, -10}, "CODEMASTERS 2/3"},
    {{-6, 5, 4, 200, 62, 245, 219, 1, 9, 31, 0, 0, 0, 169, 230, 64, 40, 241}, "CODEMASTERS 3/3"},
    {{-6, 8, 36, 200, 6, 245, 237, 120, 169, 242, -128, -10}, "SPEEDLOCK LEVELS"},
    {{-2, 7, 237, 120, 230, 128, 169, 40, 249}, "EH SERVICES 1/2"},
    {{-9, 6, 237, 95, 253, 190, 0, 48, 1, 7, 237, 120, 230, 128, 169, 40, 242}, "EH SERVICES 2/2"},
    {{-4, 3, 62, 245, 219, 1, 5, 7, 56, 2, 16, 247}, "\"PUFFY'S SAGA\" 1/2"},
    {{-4, 3, 62, 245, 219, 1, 5, 7, 48, 2, 16, 247}, "\"PUFFY'S SAGA\" 2/2"},
    {{-5, 13, 4, 200, 217, 237, 120, 217, 0, 0, 169, 230, 128, 40, 243}, "RAINBOW ARTS"},
    {{-5, 13, 4, 200, 217, 237, 120, 217, 31, 0, 169, 230, 64, 40, 243}, "GREMLIN OLD"},
    {{-6, 16, 4, 200, 217, 66, 237, 120, 217, 246, 1, 31, 208, 169, 230, 64, 40, 240}, "ICON DESIGN"},
    {{-6, 5, 4, 200, 62, 245, 219, 1, 7, 7, 169, 230, 1, 0, 40, 243}, "MULTILOAD V2"},
    {{-6, 5, 4, 200, 62, 245, 219, 1, 7, 0, 169, 216, 230, 128, 40, 243}, "\"SUPERTRUX\" (1/2)"},
    {{-6, 5, 4, 200, 62, 245, 219, 1, 6, 0, 169, 230, 128, 40, 244}, "\"SUPERTRUX\" (2/2)"},
    {{-4, 8, 20, 200, 237, 120, 230, 128, 169, 202, -128, -10}, "\"SPLIT PERSONALITIES\""},
    {{-6, 5, 4, 200, 62, 245, 219, 2, 6, 216, 169, 230, 128, 40, 243}, "\"BIRDIE\", \"JOYAUX DE BABYLONE\""},
    {{-9, 5, 121, 198, 2, 79, 218, 2, 6, 237, 120, 173, 230, 128, 194, -128, -15}, "\"KORONIS RIFT\" LEVELS"},
    {{-5, 13, 4, 200, 217, 237, 120, 217, 31, 31, 169, 230, 32, 40, 243}, "\"BOMBFUSION\""},
    {{-2, 6, 237, 120, 230, 128, 186, 194, -128, 4, 0, 2, 29, 194, -128, -12}, "\"FRANK BRUNO'S BOXING\""},
    {{-5, 11, 4, 200, 217, 237, 120, 217, 230, 128, 185, 40, 245}, "\"SONIC BOOM\", \"P-47\"..."},
    {{-7, 3, 12, 197, 1, 1, 8, 245, 237, 120, 203, 23, 193, 48, 244}, "\"CARSON CITY\" (1/2)"},
    {{-7, 3, 12, 197, 1, 1, 8, 245, 237, 120, 203, 23, 193, 56, 244}, "\"CARSON CITY\" (2/2)"},
    {{-8, 15, 4, 200, 0, 217, 6, 245, 237, 120, 217, 31, 169, 230, 64, 40, 241}, "\"LOTUS ESPRIT TURBO CHALLENGE\""},
}};

// Whether the code at `pc` (just past the tape's IN) matches a pattern; `peek` reads memory.
inline bool matches(const Pattern& pattern, std::uint16_t pc, const std::function<std::uint8_t(std::uint16_t)>& peek) {
  const auto& s = pattern.bytes;
  std::size_t i = 0;
  std::uint16_t p = pc;
  for (;;) {
    if (i + 1 >= s.size()) {
      return true;
    }
    if (s[i] == -128) {
      const auto word = static_cast<std::uint16_t>(peek(p) | peek(static_cast<std::uint16_t>(p + 1)) << 8);
      p = static_cast<std::uint16_t>(p + 2);
      const auto target = static_cast<std::uint16_t>(p + static_cast<std::int8_t>(s[i + 1]));
      if (word != target) {
        return false;
      }
      i += 2;
      continue;
    }
    p = static_cast<std::uint16_t>(p + s[i]);
    const int length = s[i + 1];
    i += 2;
    if (length == 0) {
      return true;
    }
    for (int k = 0; k < length; ++k, ++i, p = static_cast<std::uint16_t>(p + 1)) {
      if (i >= s.size() || peek(p) != static_cast<std::uint8_t>(s[i])) {
        return false;
      }
    }
  }
}

// The name of the loader whose loop is at `pc`, or empty.
inline std::string name_of(std::uint16_t pc, const std::function<std::uint8_t(std::uint16_t)>& peek) {
  for (const auto& p : kEdgeLoops) {
    if (matches(p, pc, peek)) {
      return p.name;
    }
  }
  return {};
}

} // namespace cpcec_loaders

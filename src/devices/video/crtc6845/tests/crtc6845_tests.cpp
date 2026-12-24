// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Ported from CPCHawk's CpcCrtcTests: the five CRTC types, on their own, against what the CRTC Compendium
// (ACCC) and Shaker record of each. The Shaker suites themselves are not ported.

#include "devices/video/crtc6845/crtc6845.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <initializer_list>
#include <map>
#include <memory>
#include <utility>
#include <vector>

using namespace vitrine::devices;

namespace {

struct NullListener {
  void crtc_hsync_on() {}
  void crtc_hsync_off() {}
  void crtc_vsync_on() {}
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  int crtc_split_address(int, int) { return -1; }
  [[nodiscard]] bool crtc_has_split() const { return false; }
};

using Crtc = Crtc6845<NullListener>;
using Regs = std::initializer_list<std::pair<int, int>>;

constexpr Regs kStandard = {{0, 63}, {1, 40}, {2, 46}, {3, 0x8E}, {4, 38}, {5, 0},
                            {6, 25}, {7, 30}, {8, 0},  {9, 7},    {12, 0x30}, {13, 0}};
constexpr int kLine = 64;
constexpr int kStandardFrame = 312 * kLine;
constexpr std::array<int, 5> kAllTypes = {0, 1, 2, 3, 4};

NullListener g_listener;

void program(Crtc& c, Regs regs) {
  for (const auto& [r, v] : regs) {
    c.write_port(0xBC00, r);
    c.write_port(0xBD00, v);
  }
}

std::unique_ptr<Crtc> make(int type, Regs overrides = {}) {
  auto c = std::make_unique<Crtc>(static_cast<Crtc::Type>(type), g_listener);
  REQUIRE(c->crtc_type() == type);
  program(*c, kStandard);
  program(*c, overrides);
  return c;
}

int read_register(Crtc& c, int r) {
  c.write_port(0xBC00, r);
  int d = 0;
  c.read_port(0xBF00, d);
  return d;
}

int read_status(Crtc& c) {
  int d = 0;
  c.read_port(0xBE00, d);
  return d;
}

bool run_to_vsync(Crtc& c, int limit = 400'000) {
  for (int i = 0; i < limit; ++i) {
    const bool before = c.vsync();
    c.clock();
    if (c.vsync() && !before) {
      return true;
    }
  }
  return false;
}

int measure_frame(Crtc& c) {
  if (!run_to_vsync(c) || !run_to_vsync(c)) {
    return -1;
  }
  for (int n = 1; n <= 400'000; ++n) {
    const bool before = c.vsync();
    c.clock();
    if (c.vsync() && !before) {
      return n;
    }
  }
  return -1;
}

int measure_vsync_lines(Crtc& c) {
  if (!run_to_vsync(c)) {
    return -1;
  }
  int chars = 1;
  while (c.vsync() && chars < 400'000) {
    c.clock();
    ++chars;
  }
  return chars / kLine;
}

void run_until(Crtc& c, int c4, int c9, int c0) {
  for (int i = 0; i < 400'000 && !(c.c4() == c4 && (c9 < 0 || c.c9() == c9) && c.c0() == c0); ++i) {
    c.clock();
  }
}

std::vector<int> border_columns(Crtc& c) {
  run_until(c, 5, -1, 0);
  std::vector<int> border;
  do {
    if (!c.disptmg()) {
      border.push_back(c.c0());
    }
    c.clock();
  } while (c.c0() != 0);
  return border;
}

} // namespace

TEST_CASE("CRTC: every type builds the standard frame, and R5 adds its lines", "[crtc6845]") {
  for (const int t : kAllTypes) {
    INFO("type " << t);
    CHECK(measure_frame(*make(t)) == kStandardFrame);
    CHECK(measure_frame(*make(t, {{4, 37}, {5, 8}})) == kStandardFrame);
    CHECK(measure_frame(*make(t, {{4, 37}, {5, 0}})) == 304 * kLine);
  }
}

TEST_CASE("CRTC: rows of eight bits build a frame of 262 rows of one line", "[crtc6845]") {
  for (const bool wide : {false, true}) {
    CAPTURE(wide);
    auto c = make(2, {{4, 0xFF}, {5, 6}, {6, 200}, {7, 226}, {9, 0}});
    if (wide) {
      c->set_eight_bit_rows();
      program(*c, {{4, 0xFF}, {6, 200}, {7, 226}});
    }
    CHECK(measure_frame(*c) == (wide ? 262 : 134) * kLine);
  }
}

TEST_CASE("CRTC: the VSYNC's width is programmable only on some types", "[crtc6845]") {
  const std::map<int, int> expected = {{0, 8}, {1, 16}, {2, 16}, {3, 8}, {4, 8}};
  for (const int t : kAllTypes) {
    INFO("type " << t);
    CHECK(measure_vsync_lines(*make(t)) == expected.at(t));
  }
}

TEST_CASE("CRTC: an HSYNC width of 0 suppresses it on 0 and 1, gives 16 on the rest", "[crtc6845]") {
  for (const int t : kAllTypes) {
    INFO("type " << t);
    auto c = make(t, {{3, 0x00}});
    int high = 0;
    for (int i = 0; i < kLine * 4; ++i) {
      c->clock();
      high += c->hsync() ? 1 : 0;
    }
    CHECK(high == (t == 0 || t == 1 ? 0 : 16 * 4));
  }
}

TEST_CASE("CRTC: too small an R9 overflows, except on the ASICs", "[crtc6845]") {
  for (const int t : kAllTypes) {
    INFO("type " << t);
    auto c = make(t, {{9, 7}});
    run_to_vsync(*c);
    program(*c, {{9, 3}});
    const int frame = measure_frame(*c);
    CHECK(frame > 0);
    if (t == 3 || t == 4) {
      CHECK(frame <= kStandardFrame);
    }
  }
}

TEST_CASE("CRTC: the readable registers differ by type", "[crtc6845]") {
  CHECK(read_register(*make(0), 12) == 0x30);
  CHECK(read_register(*make(1), 12) == 0);
  CHECK(read_register(*make(2), 12) == 0);
  {
    auto c2 = make(2);
    c2->write_port(0xBC00, 12);
    int driven = 0xFF;
    CHECK(c2->read_port(0xBF00, driven));  // CRTC 2 drives 0 for R12 (ACCC 21.2.2)
    CHECK(driven == 0);
  }
  CHECK(read_register(*make(1), 31) != 0);  // CRTC 1 alone reads R31 non-zero (ACCC 21.4)
  for (const int t : {3, 4}) {
    auto c = make(t);
    CHECK(read_register(*c, 12) == read_register(*c, 4));  // three bits decoded (ACCC 21.2.3)
  }
}

TEST_CASE("CRTC: a skewed border wraps round the end of the line", "[crtc6845]") {
  for (const int t : {0, 3, 4}) {
    INFO("type " << t);
    CHECK(border_columns(*make(t, {{1, 63}, {8, 0x10}})) == std::vector<int>{0});
    CHECK(border_columns(*make(t, {{1, 63}, {8, 0x20}})) == std::vector<int>{1});
    CHECK(border_columns(*make(t, {{1, 62}, {8, 0x20}})) == std::vector<int>{0, 1});
    const auto standard = border_columns(*make(t, {{8, 0x10}}));
    int min_after = 1000;
    for (const int col : standard) {
      if (col > 1) {
        min_after = std::min(min_after, col);
      }
    }
    CHECK(min_after == 41);
    CHECK(std::find(standard.begin(), standard.end(), 0) != standard.end());
    CHECK(std::find(standard.begin(), standard.end(), 1) == standard.end());
  }
}

TEST_CASE("CRTC 0: a C0 overflow does not authorise the display", "[crtc6845]") {
  auto c = make(0);
  run_until(*c, 5, -1, 50);
  program(*c, {{0, 20}});
  int last = c->c0();
  for (int i = 0; i < 300 && !(last == 255 && c->c0() == 0); ++i) {
    last = c->c0();
    c->clock();
  }
  CHECK(c->c0() == 0);
  CHECK(c->c4() == 5);  // an overflow is not a new line
  int displayed = 0;
  for (int i = 0; i < 64; ++i) {
    c->clock();
    if (c->c0() == 0) {
      break;
    }
    displayed += c->disptmg() ? 1 : 0;
  }
  CHECK(c->c0() == 0);
  CHECK(displayed == 0);
  c->clock();
  c->clock();
  CHECK(c->disptmg());  // C0 == R0 turns the display back on
}

TEST_CASE("CRTC 0: R0 = 0 on a last line runs on until C9 meets R5", "[crtc6845]") {
  auto c = make(0, {{4, 0}, {9, 0}, {5, 0}, {0, 27}});
  for (int i = 0; i < 1000; ++i) {
    c->clock();
  }
  run_until(*c, 0, -1, 0);
  const int frame_start = c->vma();
  program(*c, {{0, 0}});
  for (int i = 0; i < 20; ++i) {
    c->clock();
    INFO("character " << i);
    CHECK(c->c0() == 0);
    CHECK(c->c4() == 1);
    CHECK(c->c9() == 0);
    if (i == 5) {
      program(*c, {{13, 4}});
    }
    CHECK(c->vma() == frame_start);
  }
  program(*c, {{0, 30}});
  for (int i = 0; i < 31; ++i) {
    c->clock();
  }
  CHECK(c->c0() == 0);
  CHECK(c->c4() == 1);
  CHECK(c->c9() == 1);
  for (int line = 2; line < 32; ++line) {
    for (int i = 0; i < 31; ++i) {
      c->clock();
    }
    INFO("line " << line);
    CHECK(c->c9() == (line & 31));
  }
  for (int i = 0; i < 31; ++i) {
    c->clock();
  }
  CHECK(c->c9() == 0);
  CHECK(c->c4() == 0);
  CHECK(c->vma() == frame_start + 4);
}

TEST_CASE("CRTC: a skew lowered on C0 = 0 counts at once only on CRTC 0", "[crtc6845]") {
  for (const auto& [t, border_at_start] : {std::pair{0, false}, std::pair{3, true}, std::pair{4, true}}) {
    INFO("type " << t);
    auto c = make(t, {{1, 63}});
    run_until(*c, 5, -1, 0x38);
    program(*c, {{8, 0x10}});
    for (int i = 0; i < 64 && c->c0() != 0; ++i) {
      c->clock();
    }
    program(*c, {{8, 0}});
    CHECK(c->disptmg() == !border_at_start);
  }
}

TEST_CASE("CRTC: R1 rewritten on a border line still updates the pointer", "[crtc6845]") {
  for (const int t : kAllTypes) {
    for (const bool restore_on_last_line : {true, false}) {
      INFO("type " << t << " restore " << restore_on_last_line);
      auto c = make(t);
      run_until(*c, 4, 7, 62);
      program(*c, {{1, 0}});
      run_until(*c, 5, 0, 0);
      const int row_start = c->vma();
      int displayed = 0;
      while (c->c4() == 5) {
        if (c->c0() == 20 && (c->c9() < 7 || restore_on_last_line)) {
          program(*c, {{1, 40}});
        }
        if (c->c0() == 62) {
          program(*c, {{1, c->c9() == 7 ? 40 : 0}});
        }
        if (c->disptmg() && c->c0() > 1) {
          ++displayed;
        }
        c->clock();
      }
      CHECK(displayed == 0);
      CHECK(c->c0() == 0);
      CHECK(c->vma() == (restore_on_last_line ? row_start + 40 : row_start));
    }
  }
}

TEST_CASE("CRTC 2: interlace video fetches C9.VMA and stores the pointer mid-row", "[crtc6845]") {
  auto c = make(2, {{8, 3}});
  run_until(*c, 5, 0, 0);
  REQUIRE(c->c4() == 5);
  const int row_start = c->vma();
  const int parity = (c->ma_address() >> 11) & 1;
  for (int line = 0; line < 8; ++line) {
    INFO("line " << line);
    CHECK(c->c9() == line);
    CHECK(((c->ma_address() >> 11) & 7) == (((line & 3) << 1) | parity));
    CHECK(c->vma() == (line < 4 ? row_start : row_start + 40));
    for (int i = 0; i <= 63; ++i) {
      c->clock();
    }
  }
  CHECK(c->c4() == 6);
  CHECK(c->vma() == row_start + 80);
}

TEST_CASE("CRTC: R6 = 0 on the first line is a cancellable conflict on CRTC 0 and 2", "[crtc6845]") {
  for (const int t : {0, 2, 1}) {
    INFO("type " << t);
    const bool conflict = t != 1;
    auto c = make(t, {{1, 64}});
    for (int i = 0; i < 1000; ++i) {
      c->clock();
    }
    run_until(*c, 0, 0, 0);
    program(*c, {{6, 0}});
    for (int i = 0; i < 5; ++i) {
      c->clock();
    }
    if (conflict) {
      CHECK(c->disptmg());
      CHECK(c->border_on_second_byte());
    }
    program(*c, {{6, 25}});
    for (int i = 0; i < 64; ++i) {
      c->clock();
    }
    CHECK(c->c9() == 1);
    CHECK(c->disptmg() == conflict);
    CHECK_FALSE(c->border_on_second_byte());
    if (!conflict) {
      continue;
    }
    // kept: R6 still 0 when C0 reaches R1
    auto k = make(t);
    for (int i = 0; i < 1000; ++i) {
      k->clock();
    }
    run_until(*k, 0, 0, 0);
    program(*k, {{6, 0}});
    for (int i = 0; i < 48; ++i) {
      k->clock();
    }
    program(*k, {{6, 25}});
    for (int i = 0; i < 64 - 48 + 5; ++i) {
      k->clock();
    }
    CHECK(k->c9() == 1);
    CHECK_FALSE(k->disptmg());
  }
}

TEST_CASE("CRTC: the vertical adjustment's video pointer follows ACCC 11.2.1", "[crtc6845]") {
  for (const int t : kAllTypes) {
    auto c = make(t, {{4, 10}, {5, 16}, {9, 3}, {1, 40}, {0, 63}, {6, 10}, {7, 30}});
    for (int i = 0; i < 1000; ++i) {
      c->clock();
    }
    run_until(*c, 10, 3, 0);
    for (int i = 0; i < 64; ++i) {
      c->clock();
    }
    const int first = c->vma();
    for (int line = 0; line < 16; ++line) {
      const int expected = t == 0 ? (line < 4 ? 0 : 40) : (t == 1 || t == 2) ? 40 * (line / 4) : 0;
      INFO("type " << t << " adjustment line " << line);
      CHECK(c->c0() == 0);
      CHECK(c->vma() == first + expected);
      for (int i = 0; i < 64; ++i) {
        c->clock();
      }
    }
  }
}

TEST_CASE("CRTC: the last R7 with a VSYNC after a C4 overrun identifies the type", "[crtc6845]") {
  const std::map<int, int> last_with_vsync = {{0, 37}, {1, 38}, {2, 38}, {3, 36}, {4, 36}};
  for (const int t : kAllTypes) {
    int last = -1;
    for (int r7 = 30; r7 <= 42; ++r7) {
      if (run_to_vsync(*make(t, {{4, 36}, {9, 7}, {5, 16}, {7, r7}}), 100'000)) {
        last = r7;
      }
    }
    INFO("type " << t);
    CHECK(last == last_with_vsync.at(t));
  }
}

TEST_CASE("CRTC: the high bits of narrow registers are ignored", "[crtc6845]") {
  for (const int t : kAllTypes) {
    INFO("type " << t);
    CHECK(measure_frame(*make(t)) == measure_frame(*make(t, {{9, 0x27}, {4, 0xA6}, {5, 0xE0}, {7, 0x9E}})));
  }
  for (const int t : {3, 4}) {
    CHECK(read_register(*make(t, {{12, 0xF0}}), 12) == 0x30);  // R12 is six bits
  }
}

TEST_CASE("CRTC: the ASICs' read registers 6 and 7 are the cursor address", "[crtc6845]") {
  for (const int t : {3, 4}) {
    auto c = make(t, {{14, 0xE5}, {15, 0x9A}});
    CHECK(read_register(*c, 14) == 0x25);
    CHECK(read_register(*c, 15) == 0x9A);
    CHECK(read_register(*c, 6) == 0x25);
  }
}

TEST_CASE("CRTC: the status port differs by type", "[crtc6845]") {
  for (const int t : {0, 2}) {
    const int s = read_status(*make(t));
    CHECK((s == 255 || s == 127));
  }
  for (const int t : {3, 4}) {
    auto c = make(t);
    c->write_port(0xBC00, 12);
    CHECK(read_register(*c, 12) == read_status(*c));
  }
}

TEST_CASE("CRTC 1: the light pen flag is set at power-on and cleared by reading R16", "[crtc6845]") {
  auto c = make(1);
  c->hard_reset();
  CHECK((read_status(*c) & 0x40) == 0x40);
  read_register(*c, 16);
  CHECK((read_status(*c) & 0x40) == 0);
}

TEST_CASE("CRTC 1: status bit 5 tracks the border", "[crtc6845]") {
  auto c = make(1);
  run_to_vsync(*c);
  bool set = false, clear = false;
  for (int i = 0; i < kStandardFrame * 2; ++i) {
    c->clock();
    ((read_status(*c) & 0x20) != 0 ? set : clear) = true;
  }
  CHECK(set);
  CHECK(clear);
}

TEST_CASE("CRTC: VSYNC re-entry is unprotected on the ASICs", "[crtc6845]") {
  for (const int t : kAllTypes) {
    INFO("type " << t);
    auto c = make(t, {{4, 0}, {7, 0}});
    run_to_vsync(*c, 100'000);
    int high = 0;
    for (int i = 0; i < kLine * 64; ++i) {
      c->clock();
      high += c->vsync() ? 1 : 0;
    }
    if (t == 3 || t == 4) {
      CHECK(high == kLine * 64);
    } else {
      CHECK(high < kLine * 64);
    }
  }
}

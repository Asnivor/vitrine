// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Ported from CPCHawk's CpcCrtcCountingTests: how each CRTC type counts (C0, C4, C9, the adjustment, the
// syncs) when its registers are rewritten mid-frame, after the CRTC Compendium (ACCC) and Shaker's
// photographs of real chips.

#include "devices/video/crtc6845/crtc6845.h"

#include <catch2/catch_test_macros.hpp>

#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace vitrine::devices;

namespace {

struct Listener {
  int hsync_rises = 0;
  void crtc_hsync_on() { ++hsync_rises; }
  void crtc_hsync_off() {}
  void crtc_vsync_on() {}
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  int crtc_split_address(int, int) { return -1; }
  [[nodiscard]] bool crtc_has_split() const { return false; }
};

using Crtc = Crtc6845<Listener>;
using Regs = std::initializer_list<std::pair<int, int>>;

constexpr Regs kStandard = {{0, 63}, {1, 40}, {2, 46}, {3, 0x8E}, {4, 38}, {5, 0},
                            {6, 25}, {7, 30}, {8, 0},  {9, 7},    {12, 0x30}, {13, 0}};
constexpr std::array<int, 5> kAllTypes = {0, 1, 2, 3, 4};

// A CRTC with its own listener (for counting HSYNC rises).
struct Rig {
  Listener l;
  std::unique_ptr<Crtc> c;
  Crtc* operator->() { return c.get(); }
  Crtc& operator*() { return *c; }
};

void write(Crtc& c, int r, int v) {
  c.write_port(0xBC00, r);
  c.write_port(0xBD00, v);
}

std::unique_ptr<Rig> make(int type, Regs overrides = {}) {
  auto r = std::make_unique<Rig>();
  r->c = std::make_unique<Crtc>(static_cast<Crtc::Type>(type), r->l);
  for (const auto& [reg, v] : kStandard) {
    write(*r->c, reg, v);
  }
  for (const auto& [reg, v] : overrides) {
    write(*r->c, reg, v);
  }
  return r;
}

bool advance_to(Crtc& c, int c4, int c9, int limit = 500'000) {
  for (int i = 0; i < limit; ++i) {
    c.clock();
    if (c.c0() == 0 && c.c4() == c4 && c.c9() == c9) {
      return true;
    }
  }
  return false;
}
void advance_to_column(Crtc& c, int c0) {
  for (int i = 0; i < 300 && c.c0() != c0; ++i) {
    c.clock();
  }
}
void finish_line(Crtc& c) {
  for (int i = 0; i < 300; ++i) {
    c.clock();
    if (c.c0() == 0) {
      return;
    }
  }
}

} // namespace

TEST_CASE("CRTC 1: R6 = 0 across the frame start can still be taken back", "[crtc6845][counting]") {
  auto carried = make(1);
  REQUIRE(advance_to(**carried, 5, 0));
  write(**carried, 6, 0);
  REQUIRE(advance_to(**carried, 0, 2));
  CHECK_FALSE((*carried)->disptmg());
  advance_to_column(**carried, 10);
  write(**carried, 6, 25);
  finish_line(**carried);
  for (int i = 0; i < 20; ++i) {
    (*carried)->clock();
  }
  CHECK((*carried)->disptmg());

  auto written = make(1);
  REQUIRE(advance_to(**written, 0, 2));
  advance_to_column(**written, 10);
  write(**written, 6, 0);
  write(**written, 6, 25);
  finish_line(**written);
  for (int i = 0; i < 20; ++i) {
    (*written)->clock();
  }
  CHECK_FALSE((*written)->disptmg());
}

TEST_CASE("CRTC 0: last-line writes during the adjustment", "[crtc6845][counting]") {
  const auto lines = [](int reg, int val) {
    auto r = make(0, {{5, 12}});
    REQUIRE(advance_to(**r, 38, 7));
    advance_to_column(**r, 10);
    if (reg >= 0) {
      write(**r, reg, val);
    }
    std::string seen;
    for (int line = 0; line < 20; ++line) {
      finish_line(**r);
      seen += (seen.empty() ? "" : " ") + std::to_string((*r)->c4()) + "," + std::to_string((*r)->c9());
      if ((*r)->c4() == 0 && (*r)->c9() == 0) {
        break;
      }
    }
    return seen;
  };
  CHECK(lines(-1, 0) == "39,0 39,1 39,2 39,3 39,4 39,5 39,6 39,7 39,8 39,9 39,10 39,11 0,0");
  CHECK(lines(4, 37) == "38,8 38,9 38,10 38,11 0,0");
  CHECK(lines(9, 9) == "38,8 38,9 39,0 39,1 39,2 39,3 39,4 39,5 39,6 39,7 39,8 39,9 39,10 39,11 0,0");
}

TEST_CASE("CRTC: R9 lowered below C9 overflows, except on the ASICs; R9 = C9 ends the row", "[crtc6845][counting]") {
  for (const int t : kAllTypes) {
    for (int c9 = 1; c9 <= 6; ++c9) {
      INFO("type " << t << " C9 " << c9);
      {
        auto r = make(t);
        REQUIRE(advance_to(**r, 5, c9));
        advance_to_column(**r, 10);
        write(**r, 9, 0);
        finish_line(**r);
        const bool asic = t == 3 || t == 4;
        CHECK((*r)->c9() == (asic ? 0 : c9 + 1));
        CHECK((*r)->c4() == (asic ? 6 : 5));
      }
      {
        auto r = make(t);
        REQUIRE(advance_to(**r, 5, c9));
        advance_to_column(**r, 10);
        write(**r, 9, c9);
        finish_line(**r);
        CHECK((*r)->c9() == 0);
        CHECK((*r)->c4() == 6);
      }
    }
  }
}

TEST_CASE("CRTC: a late R9 write on the last line saves the frame only on CRTC 1", "[crtc6845][counting]") {
  for (const int t : {0, 1, 3, 4}) {
    INFO("type " << t);
    auto r = make(t);
    REQUIRE(advance_to(**r, 38, 7));
    advance_to_column(**r, 20);
    write(**r, 9, 0);
    finish_line(**r);
    const bool ended = (*r)->c4() == 0 && (*r)->c9() == 0;
    CHECK(ended == (t != 1));
  }
}

TEST_CASE("CRTC 2: an R9 write inside HSYNC doesn't make the last line (Shaker C7)", "[crtc6845][counting]") {
  for (const int c0 : {44, 45, 46, 47, 48, 52, 55, 58, 59, 60, 61}) {
    INFO("C0 " << c0);
    const bool taken = c0 <= 46 || c0 >= 60;
    auto r = make(2, {{4, 1}});
    REQUIRE(advance_to(**r, 1, 1));
    advance_to_column(**r, c0);
    write(**r, 9, 1);
    finish_line(**r);
    CHECK((*r)->c4() == (taken ? 0 : 2));
    CHECK((*r)->c9() == 0);
  }
}

TEST_CASE("CRTC 2: an HSYNC overflowing onto the last line stops it ending the frame", "[crtc6845][counting]") {
  auto r = make(2, {{4, 1}, {9, 1}, {2, 50}, {3, 0x8F}});
  REQUIRE(advance_to(**r, 1, 1));
  advance_to_column(**r, 5);
  write(**r, 3, 0x8C);
  finish_line(**r);
  CHECK((*r)->c4() == 2);
  CHECK((*r)->c9() == 0);
  auto control = make(2, {{4, 1}, {9, 1}, {2, 50}, {3, 0x8F}});
  REQUIRE(advance_to(**control, 1, 0));
  advance_to_column(**control, 5);
  write(**control, 3, 0x8C);
  finish_line(**control);
  finish_line(**control);
  CHECK((*control)->c4() == 0);
  CHECK((*control)->c9() == 0);
}

TEST_CASE("CRTC 2: a VSYNC on the character after HSYNC is a ghost", "[crtc6845][counting]") {
  for (const auto& [r3, ghost] : {std::pair{0x8D, false}, std::pair{0x8E, true}, std::pair{0x8F, true}}) {
    INFO("R3 " << r3);
    auto r = make(2, {{2, 50}, {3, r3}, {7, 5}});
    REQUIRE(advance_to(**r, 5, 0));
    CHECK((*r)->vsync() == !ghost);
  }
}

TEST_CASE("CRTC 1: R5 = 0 during the adjustment holds it until a non-zero R5", "[crtc6845][counting]") {
  auto control = make(1, {{4, 1}, {9, 1}, {5, 4}});
  REQUIRE(advance_to(**control, 1, 1));
  for (int i = 0; i < 5; ++i) {
    finish_line(**control);
  }
  CHECK((*control)->c4() == 0);
  CHECK((*control)->c9() == 0);
  auto r = make(1, {{4, 1}, {9, 1}, {5, 4}});
  REQUIRE(advance_to(**r, 1, 1));
  finish_line(**r);
  advance_to_column(**r, 5);
  write(**r, 5, 0);
  for (int i = 0; i < 40; ++i) {
    finish_line(**r);
    INFO("line " << i + 1);
    CHECK_FALSE(((*r)->c4() == 0 && (*r)->c9() == 0));
  }
  write(**r, 5, 3);
  int lines = 0;
  while (lines < 40 && !((*r)->c4() == 0 && (*r)->c9() == 0)) {
    finish_line(**r);
    ++lines;
  }
  CHECK(lines < 40);
}

TEST_CASE("CRTC: a VSYNC width written below the count runs on through the wrap (Shaker DR)", "[crtc6845][counting]") {
  for (const auto& [t, lines] : {std::pair{0, 24}, std::pair{1, 16}, std::pair{2, 16}, std::pair{3, 24}, std::pair{4, 24}}) {
    INFO("type " << t);
    auto r = make(t, {{3, 0x0E}, {7, 5}});
    REQUIRE(advance_to(**r, 5, 0));
    int counted = 0;
    while (counted < 8) {
      finish_line(**r);
      ++counted;
    }
    CHECK((*r)->vsync());
    write(**r, 3, 0x8E);
    while ((*r)->vsync() && counted < 64) {
      finish_line(**r);
      ++counted;
    }
    CHECK(counted == lines);
  }
}

TEST_CASE("CRTC 0: R7 written on a row's last character starts no VSYNC (Shaker B6)", "[crtc6845][counting]") {
  for (const auto& [c9, c0, starts] : {std::tuple{7, 63, false}, std::tuple{7, 62, true}, std::tuple{3, 63, true}}) {
    INFO("C9 " << c9 << " C0 " << c0);
    auto r = make(0, {{7, 100}});
    REQUIRE(advance_to(**r, 5, c9));
    advance_to_column(**r, c0);
    write(**r, 7, 5);
    (*r)->clock();
    CHECK((*r)->vsync() == starts);
  }
}

TEST_CASE("CRTC: R7 written with the current C4 starts VSYNC, except on the ASICs", "[crtc6845][counting]") {
  for (const int t : kAllTypes) {
    INFO("type " << t);
    auto r = make(t, {{7, 100}});
    REQUIRE(advance_to(**r, 5, 0));
    advance_to_column(**r, 20);
    REQUIRE_FALSE((*r)->vsync());
    write(**r, 7, 5);
    (*r)->clock();
    CHECK((*r)->vsync() == !(t == 3 || t == 4));
  }
}

TEST_CASE("CRTC 0: R7 written early blocks the VSYNC", "[crtc6845][counting]") {
  auto r = make(0, {{7, 100}});
  REQUIRE(advance_to(**r, 5, 0));
  advance_to_column(**r, 1);
  write(**r, 7, 5);
  bool any = false;
  for (int i = 0; i < 200; ++i) {
    (*r)->clock();
    any |= (*r)->vsync();
  }
  CHECK_FALSE(any);
}

TEST_CASE("CRTC: a mid-line R7 VSYNC's length differs between CRTC 0 and 1", "[crtc6845][counting]") {
  std::map<int, int> lengths;
  for (const auto& [t, full_lines] : {std::pair{0, 16}, std::pair{1, 15}}) {
    for (const int column : {20, 30}) {
      auto r = make(t, {{7, 100}, {3, 0x0E}});
      REQUIRE(advance_to(**r, 5, 0));
      advance_to_column(**r, column);
      write(**r, 7, 5);
      int chars = 0;
      while (!(*r)->vsync() && chars < 5000) {
        (*r)->clock();
        ++chars;
      }
      REQUIRE((*r)->vsync());
      chars = 0;
      while ((*r)->vsync() && chars < 200'000) {
        (*r)->clock();
        ++chars;
      }
      if (column == 30) {
        INFO("type " << t);
        CHECK(chars / 64 == full_lines);  // counting from the first full line
      }
      lengths[t] = chars / 64;
    }
  }
  CHECK(lengths[0] != lengths[1]);
}

TEST_CASE("CRTC 0: a blocked VSYNC holds within the row and lifts when C4 moves on", "[crtc6845][counting]") {
  auto r = make(0, {{7, 100}});
  REQUIRE(advance_to(**r, 5, 0));
  advance_to_column(**r, 1);
  write(**r, 7, 5);
  advance_to_column(**r, 20);
  write(**r, 7, 16);
  advance_to_column(**r, 28);
  write(**r, 7, 5);
  bool any = false;
  for (int i = 0; i < 64 * 7; ++i) {
    (*r)->clock();
    any |= (*r)->vsync();
  }
  CHECK_FALSE(any);
  auto lifted = make(0, {{7, 100}});
  REQUIRE(advance_to(**lifted, 5, 0));
  advance_to_column(**lifted, 1);
  write(**lifted, 7, 5);
  advance_to_column(**lifted, 20);
  write(**lifted, 7, 6);
  REQUIRE(advance_to(**lifted, 6, 0));
  advance_to_column(**lifted, 3);
  CHECK((*lifted)->vsync());
}

TEST_CASE("CRTC 2: a ghost VSYNC blocks for its sixteen lines", "[crtc6845][counting]") {
  auto r = make(2, {{2, 50}, {3, 0x8E}, {7, 5}});
  REQUIRE(advance_to(**r, 5, 0));
  CHECK_FALSE((*r)->vsync());
  REQUIRE(advance_to(**r, 6, 0));
  advance_to_column(**r, 5);
  write(**r, 7, 6);
  bool any = false;
  for (int i = 0; i < 64 * 7; ++i) {
    (*r)->clock();
    any |= (*r)->vsync();
  }
  CHECK_FALSE(any);
}

TEST_CASE("CRTC 2: an HSYNC on C0 = 0 lets C4 run past R4", "[crtc6845][counting]") {
  for (const auto& [t, runs_on] : {std::pair{2, true}, std::pair{1, false}, std::pair{0, false}}) {
    INFO("type " << t);
    auto r = make(t, {{2, 0}, {4, 5}, {7, 100}});
    CHECK(advance_to(**r, 6, 0, 64 * 8 * 20) == runs_on);
  }
}

TEST_CASE("CRTC 1: a block-out R0 at the wrap is compared on six bits (Shaker B6, A4)", "[crtc6845][counting]") {
  const auto at_the_wrap = [](int t, int short_r0) {
    auto r = make(t);
    REQUIRE(advance_to(**r, 2, 0));
    advance_to_column(**r, 5);
    if (short_r0 != 63) {
      write(**r, 0, short_r0);
    }
    advance_to_column(**r, short_r0);
    (*r)->clock();
    REQUIRE((*r)->c0() == 0);
    REQUIRE((*r)->c9() == 1);
    return r;
  };
  const auto put = [](Crtc& c, int r0, bool block_out) {
    c.set_write_is_block_out(block_out);
    write(c, 0, r0);
    c.set_write_is_block_out(false);
  };
  for (const int t : kAllTypes) {
    INFO("type " << t);
    const bool runs_on = t == 1;
    auto r = at_the_wrap(t, 19);
    put(**r, 63, true);
    CHECK((*r)->c0() == (runs_on ? 20 : 0));
    CHECK((*r)->c9() == (runs_on ? 0 : 1));
    r = at_the_wrap(t, 19);
    put(**r, 63, false);
    CHECK((*r)->c0() == 0);
    r = at_the_wrap(t, 63);
    put(**r, 127, true);
    CHECK((*r)->c0() == 0);
  }
  // through a savestate taken between the wrap and the write
  auto saved = at_the_wrap(1, 19);
  std::vector<std::byte> bytes;
  {
    auto w = vitrine::emu::StateArchive::writer(bytes);
    (*saved)->sync_state(w);
  }
  auto loaded = make(1);
  {
    auto rd = vitrine::emu::StateArchive::reader(bytes);
    (*loaded)->sync_state(rd);
  }
  put(**loaded, 63, true);
  CHECK((*loaded)->c0() == 20);
}

TEST_CASE("CRTC 0: R0 = 0 on the additional line holds the adjustment", "[crtc6845][counting]") {
  auto r = make(0, {{5, 1}});
  REQUIRE(advance_to(**r, 39, 0));
  write(**r, 0, 0);
  for (int i = 0; i < 200; ++i) {
    (*r)->clock();
  }
  CHECK((*r)->c4() == 39);
  CHECK((*r)->c9() == 0);
  write(**r, 0, 63);
  finish_line(**r);
  CHECK((*r)->c4() == 0);
  CHECK((*r)->c9() == 0);
}

TEST_CASE("CRTC 0: R6 = 0 after the first line of an R0 = 0 run is the border", "[crtc6845][counting]") {
  auto r = make(0);
  REQUIRE(advance_to(**r, 0, 0));
  write(**r, 0, 0);
  for (int i = 0; i < 20; ++i) {
    (*r)->clock();
  }
  CHECK((*r)->c4() == 0);
  CHECK((*r)->c9() == 0);
  write(**r, 6, 0);
  for (int i = 0; i < 10; ++i) {
    (*r)->clock();
    CHECK_FALSE((*r)->disptmg());
  }
  write(**r, 6, 13);
  write(**r, 0, 63);
  for (int i = 0; i < 100; ++i) {
    (*r)->clock();
  }
  CHECK_FALSE((*r)->disptmg());
}

TEST_CASE("CRTC: an undisturbed frame counts identically on every type", "[crtc6845][counting]") {
  std::map<int, std::string> trace;
  for (const int t : kAllTypes) {
    auto r = make(t);
    for (int i = 0; i < 20'000; ++i) {
      (*r)->clock();
    }
    std::string s;
    for (int i = 0; i < 400; ++i) {
      (*r)->clock();
      s += std::to_string((*r)->c0()) + "," + std::to_string((*r)->c4()) + "," + std::to_string((*r)->c9()) + ";";
    }
    trace[t] = s;
  }
  for (const int t : {1, 2, 3, 4}) {
    INFO("type " << t);
    CHECK(trace[0] == trace[t]);
  }
}

TEST_CASE("CRTC: an infinite HSYNC is possible on every type but CRTC 0", "[crtc6845][counting]") {
  for (const int t : kAllTypes) {
    INFO("type " << t);
    auto r = make(t, {{0, 0}, {2, 0}, {3, 0x01}});
    for (int i = 0; i < 200; ++i) {
      (*r)->clock();
    }
    int high = 0;
    for (int i = 0; i < 2000; ++i) {
      (*r)->clock();
      high += (*r)->hsync() ? 1 : 0;
    }
    if (t == 0) {
      CHECK(high < 2000);
    } else {
      CHECK(high == 2000);
    }
  }
}

TEST_CASE("CRTC: an HSYNC ending on R2 overflows C3l", "[crtc6845][counting]") {
  for (const int t : kAllTypes) {
    INFO("type " << t);
    auto r = make(t, {{0, 4}, {2, 0}, {3, 0x05}});
    for (int i = 0; i < 200; ++i) {
      (*r)->clock();
    }
    r->l.hsync_rises = 0;
    constexpr int kWindow = 25 * 40;
    int high = 0;
    for (int i = 0; i < kWindow; ++i) {
      (*r)->clock();
      high += (*r)->hsync() ? 1 : 0;
    }
    CHECK(high == (t == 0 ? kWindow / 2 : kWindow * 21 / 25));
    CHECK(r->l.hsync_rises == (t == 0 ? kWindow / 10 : t == 1 ? 2 * kWindow / 25 : kWindow / 25));
  }
}

TEST_CASE("CRTC: a small R0 freezes C9 on CRTC 0 only", "[crtc6845][counting]") {
  for (const int t : kAllTypes) {
    INFO("type " << t);
    auto r = make(t);
    REQUIRE(advance_to(**r, 5, 3));
    advance_to_column(**r, 10);
    write(**r, 0, 0);
    const int before = (*r)->c9();
    for (int i = 0; i < 500; ++i) {
      (*r)->clock();
    }
    CHECK(((*r)->c9() == before) == (t == 0));
  }
}

TEST_CASE("CRTC: an offset is taken mid character row only on CRTC 1", "[crtc6845][counting]") {
  for (const int t : kAllTypes) {
    INFO("type " << t);
    auto r = make(t);
    REQUIRE(advance_to(**r, 0, 3));
    advance_to_column(**r, 10);
    write(**r, 12, 0x20);
    write(**r, 13, 0x00);
    finish_line(**r);
    (*r)->clock();
    CHECK((((*r)->vma() & 0x3F00) == 0x2000) == (t == 1));
  }
}

TEST_CASE("CRTC: R6 = 0 gives CRTC 1 a border it can take back again", "[crtc6845][counting]") {
  for (const int t : kAllTypes) {
    INFO("type " << t);
    auto r = make(t);
    REQUIRE(advance_to(**r, 5, 0));
    advance_to_column(**r, 10);
    write(**r, 6, 0);
    (*r)->clock();
    CHECK((!(*r)->disptmg()) == (t == 1));
    if (t != 1) {
      continue;
    }
    write(**r, 6, 30);
    finish_line(**r);
    for (int i = 0; i < 20; ++i) {
      (*r)->clock();
    }
    CHECK((*r)->disptmg());
  }
}

TEST_CASE("CRTC: interlace adds a line to alternate frames", "[crtc6845][counting]") {
  for (const int t : kAllTypes) {
    INFO("type " << t);
    auto r = make(t, {{8, 3}});
    for (int i = 0; i < 200'000; ++i) {
      (*r)->clock();
    }
    std::vector<int> lengths;
    for (int f = 0; f < 4; ++f) {
      int n = 0;
      bool was = (*r)->vsync();
      while (n < 100'000) {
        (*r)->clock();
        ++n;
        if ((*r)->vsync() && !was) {
          break;
        }
        was = (*r)->vsync();
      }
      lengths.push_back(n);
    }
    CHECK((lengths[0] != lengths[1] || lengths[1] != lengths[2]));
  }
}

TEST_CASE("CRTC: RFD lets CRTC 1 take the offset mid-frame, at the right moment only", "[crtc6845][counting]") {
  for (const int t : kAllTypes) {
    INFO("type " << t);
    auto r = make(t);
    REQUIRE(advance_to(**r, 5, 1));
    write(**r, 12, 0x20);
    write(**r, 13, 0);
    advance_to_column(**r, 63);
    write(**r, 5, 1);
    write(**r, 5, 0);
    finish_line(**r);
    CHECK(((*r)->vma() == 0x2000) == (t == 1));
  }
  {
    auto r = make(1, {{5, 1}});
    advance_to(**r, 5, 1);
    write(**r, 12, 0x20);
    write(**r, 13, 0);
    advance_to_column(**r, 63);
    write(**r, 5, 2);  // non-zero to non-zero
    finish_line(**r);
    CHECK((*r)->vma() != 0x2000);
  }
  {
    auto r = make(1);
    advance_to(**r, 5, 1);
    write(**r, 12, 0x20);
    write(**r, 13, 0);
    advance_to_column(**r, 20);  // the wrong column
    write(**r, 5, 1);
    write(**r, 5, 0);
    finish_line(**r);
    CHECK((*r)->vma() != 0x2000);
  }
}

TEST_CASE("CRTC 1: IVM counts scanlines in twos", "[crtc6845][counting]") {
  auto r = make(1, {{8, 3}});
  REQUIRE(advance_to(**r, 2, 0));
  std::vector<int> seen;
  const int c4 = (*r)->c4();
  for (int i = 0; i < 5000 && (*r)->c4() == c4; ++i) {
    if ((*r)->c0() == 0) {
      seen.push_back((*r)->c9());
    }
    (*r)->clock();
  }
  CHECK(seen == std::vector<int>{0, 2, 4, 6});
}

TEST_CASE("CRTC: a short line before R7 loses the VSYNC on CRTC 0 only (Shaker A I)", "[crtc6845][counting]") {
  for (const int t : kAllTypes) {
    INFO("type " << t);
    auto r = make(t);
    REQUIRE(advance_to(**r, 29, 7));
    write(**r, 0, 0);
    bool saw = false;
    for (int i = 0; i < 40; ++i) {
      (*r)->clock();
      saw |= (*r)->vsync();
    }
    if (t == 0) {
      CHECK((*r)->c4() == 30);
      CHECK_FALSE(saw);
    } else {
      CHECK(saw);
    }
  }
}

namespace {

std::unique_ptr<Rig> shrink_then_grow_r0(int c4, int c9, int grown_to = 63) {
  auto r = make(0);
  REQUIRE(advance_to(**r, c4, c9));
  write(**r, 0, 1);
  advance_to_column(**r, 1);
  write(**r, 0, grown_to);
  return r;
}

} // namespace

TEST_CASE("CRTC 0: R0 grown out of 1", "[crtc6845][counting]") {
  {
    auto r = shrink_then_grow_r0(5, 7);
    CHECK((*r)->c4() == 5);  // not before C0 reaches 2
    advance_to_column(**r, 2);
    CHECK((*r)->c4() == 6);
    CHECK((*r)->c9() == 7);
  }
  {
    auto r = shrink_then_grow_r0(5, 3);
    advance_to_column(**r, 2);
    CHECK((*r)->c4() == 5);  // C9 was not at R9
  }
  {
    auto r = make(0);
    REQUIRE(advance_to(**r, 5, 7));
    write(**r, 0, 1);
    advance_to_column(**r, 0);
    write(**r, 0, 63);
    advance_to_column(**r, 2);
    CHECK((*r)->c4() == 5);  // widening at C0 = 0 avoids it
  }
  {
    auto r = shrink_then_grow_r0(38, 7);
    advance_to_column(**r, 2);
    CHECK((*r)->c4() == 39);
    std::vector<int> seen;
    for (int i = 0; i < 64 && seen.size() < 40; ++i) {
      finish_line(**r);
      if ((*r)->c4() == 0 && (*r)->c9() == 0) {
        break;
      }
      seen.push_back((*r)->c9());
    }
    std::vector<int> expected;
    for (int c9 = 8; c9 <= 31; ++c9) {
      expected.push_back(c9);
    }
    CHECK(seen == expected);
  }
  {
    auto r = shrink_then_grow_r0(38, 7);
    write(**r, 6, 0);
    for (int i = 0; i < 64 && !((*r)->c4() == 0 && (*r)->c9() == 0); ++i) {
      finish_line(**r);
    }
    CHECK((*r)->c4() == 0);
    CHECK((*r)->c9() == 0);
    for (int i = 0; i < 5; ++i) {
      (*r)->clock();
    }
    CHECK((*r)->disptmg());
    CHECK((*r)->border_on_second_byte());
  }
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The VDG (devices/video/mc6847): its line and field timing, a text row through the character generator, SG4's
// colours, the graphics modes' bytes a line and their colours, the borders.

#include "devices/video/mc6847/mc6847.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

using namespace vitrine::devices;
using C = Vdg6847Colour;

struct Host;
using Vdg = Mc6847<Host>;

struct Host {
  std::vector<std::pair<std::int64_t, bool>> hs, fs;
  std::int64_t now = 0;
  std::vector<std::uint16_t> data = std::vector<std::uint16_t>(64, 0);  // what each fetch gives, by byte
  int fetched = 0;
  int pos = 0;  // the byte the line is at (each line starts again at data[0])
  std::array<std::uint8_t, vdg::kLineDuration> last_line{};
  int lines = 0;
  void vdg_hs(bool level) {
    hs.push_back({now, level});
    if (!level) pos = 0;
  }
  void vdg_fs(bool level) { fs.push_back({now, level}); }
  void vdg_fetch(int n, std::uint16_t* dest) {
    for (int i = 0; i < n; ++i) dest[i] = data[static_cast<std::size_t>((pos + i) % 64)];
    pos += n;
    fetched += n;
  }
  void vdg_render_line(unsigned, const std::uint8_t* c) {
    std::copy(c, c + vdg::kLineDuration, last_line.begin());
    ++lines;
  }
};

// runs the VDG's events up to `t`
void run_to(Vdg& v, Host& h, std::int64_t t) {
  while (v.next_event() <= t) {
    h.now = v.next_event();
    v.run_event(h.now);
  }
  h.now = t;
}

std::uint8_t pixel_at(const Host& h, int x) { return h.last_line[static_cast<std::size_t>(vdg::kActiveLineStart + x)]; }

} // namespace

TEST_CASE("MC6847: a line is 912 ticks, a field 262 lines, FS falls after the active area", "[mc6847]") {
  Host h;
  Vdg v(h);
  run_to(v, h, static_cast<std::int64_t>(vdg::kLineDuration) * 262 * 2);
  REQUIRE(h.hs.size() >= 4);
  CHECK(h.hs[0] == std::pair<std::int64_t, bool>{912, false});
  CHECK(h.hs[1] == std::pair<std::int64_t, bool>{912 + vdg::kHsRisingEdge, true});
  CHECK(h.hs[2].first == 2 * 912);
  REQUIRE(h.fs.size() >= 3);
  // FS falls as line 230 starts, rises at line 0 (262 lines later than the first line's start)
  CHECK(h.fs[0] == std::pair<std::int64_t, bool>{912LL * vdg::kActiveAreaEnd, false});
  CHECK(h.fs[1] == std::pair<std::int64_t, bool>{912LL * 262, true});
  CHECK(h.fs[2].first - h.fs[0].first == 912LL * 262);
}

TEST_CASE("MC6847: text through the character generator, inverse, and the black border", "[mc6847]") {
  Host h;
  Vdg v(h);
  // 'A' (&41 with A/S low) normal, then '@' inverse (bit 6 clear: INV wired from D6, as the Dragon does)
  h.data[0] = 0x41 | 0x100;  // INV set: shows as dark on light (the Dragon's normal text)
  h.data[1] = 0x00;          // '@' with INV clear: light on dark
  // to the first active line's end; row 3 of the font is the first lit one
  run_to(v, h, 912LL * (vdg::kActiveAreaStart + 4));
  // the line rendered last is active row 3 ('A' = &08 at row 3: one pixel lit at bit 3)
  const auto fg = static_cast<std::uint8_t>(C::Green), bg = static_cast<std::uint8_t>(C::DarkGreen);
  // 'A' inverted: font &08 -> &F7: lit (green) except bit 3 (pixels are 2 half-pixels each, 8 a byte)
  CHECK(pixel_at(h, 0) == fg);
  CHECK(pixel_at(h, 2 * 4) == bg);
  CHECK(pixel_at(h, 2 * 5) == fg);
  CHECK(h.last_line[static_cast<std::size_t>(vdg::kLeftBorderStart + 4)] == static_cast<std::uint8_t>(C::Black));
}

TEST_CASE("MC6847: SG4 blocks take their colour from bits 4-6", "[mc6847]") {
  Host h;
  Vdg v(h);
  h.data[0] = 0x200 | 0x80 | (3 << 4) | 0x05;  // A/S: semigraphics; colour 3 (red); top right and bottom right lit
  run_to(v, h, 912LL * (vdg::kActiveAreaStart + 2));
  CHECK(pixel_at(h, 0) == static_cast<std::uint8_t>(C::Black));
  CHECK(pixel_at(h, 8) == static_cast<std::uint8_t>(C::Red));
}

TEST_CASE("MC6847: the graphics modes: CG and RG colours, bytes a line, the border", "[mc6847]") {
  Host h;
  Vdg v(h);
  v.set_mode(0x80 | (7 << 4) | 0x08, 0);  // A/G: G, GM 7 (RG6: 256 across), CSS: black and white ("buff")
  h.data[0] = 0x80;  // the first pixel lit
  run_to(v, h, 912LL * (vdg::kActiveAreaStart + 2));
  CHECK(pixel_at(h, 0) == static_cast<std::uint8_t>(C::White));
  CHECK(pixel_at(h, 2) == static_cast<std::uint8_t>(C::Black));
  CHECK(h.last_line[static_cast<std::size_t>(vdg::kLeftBorderStart + 4)] == static_cast<std::uint8_t>(C::White));

  Host h2;
  Vdg v2(h2);
  v2.set_mode(0x80 | (6 << 4), 0);  // CG6: 128 across, four colours, CSS 0: green, yellow, blue, red
  h2.data[0] = 0x1B;                 // 00 01 10 11
  run_to(v2, h2, 912LL * (vdg::kActiveAreaStart + 2));
  CHECK(pixel_at(h2, 0) == static_cast<std::uint8_t>(C::Green));
  CHECK(pixel_at(h2, 4) == static_cast<std::uint8_t>(C::Yellow));
  CHECK(pixel_at(h2, 8) == static_cast<std::uint8_t>(C::Blue));
  CHECK(pixel_at(h2, 12) == static_cast<std::uint8_t>(C::Red));
}

namespace {

// AMI's S68047 on 32 bytes of 55h.
struct AmiHost {
  int fetched = 0;
  std::array<std::uint8_t, vdg::kLineDuration> line{};
  void vdg_hs(bool /*level*/) { fetched = 0; }
  void vdg_fs(bool /*level*/) {}
  void vdg_fetch(int count, std::uint16_t* data) {
    std::fill_n(data, count, std::uint16_t{0x55});
    fetched += count;
  }
  void vdg_render_line(unsigned, const std::uint8_t* colours) {
    std::copy(colours, colours + vdg::kLineDuration, line.begin());
  }
};
using Ami = Mc6847<AmiHost, VdgKind::S68047>;

} // namespace

TEST_CASE("S68047: Graphics 5 has 256 dots, in the second set's cyan-blue with a border of the same", "[mc6847]") {
  AmiHost host;
  Ami chip(host);
  chip.reset(0);
  chip.set_mode(0x80 | (5 << 4) | 0x08, 0);
  STATIC_REQUIRE(Ami::kLineTicks == 910);
  while (chip.scanline() < static_cast<unsigned>(vdg::kActiveAreaStart) + 2) {
    chip.run_event(chip.next_event());
  }
  const auto at = [&host](int x) { return static_cast<S68047Colour>(host.line[static_cast<std::size_t>(x)]); };
  CHECK(at(vdg::kActiveLineStart - 2) == S68047Colour::DotCyanBlue);
  CHECK(at(vdg::kActiveLineStart) == S68047Colour::GroundCyanBlue);
  CHECK(at(vdg::kActiveLineStart + 2) == S68047Colour::DotCyanBlue);
  CHECK(at(vdg::kActiveLineStart + 510) == S68047Colour::DotCyanBlue);
}

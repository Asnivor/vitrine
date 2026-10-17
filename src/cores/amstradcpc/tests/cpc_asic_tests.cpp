// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Ported from CPCHawk's CpcAsicTests, CpcGateArrayTests and CpcGateArrayInterruptTests: Z80 programs run
// from a cartridge, unlocking the Plus ASIC and exercising its palette, PRI, split screen, soft scroll,
// sprites, DMA sound and analogue inputs; the Gate Array's colours and its interrupt counter.

#include "cores/amstradcpc/tests/cpc_test_support.h"

#include <cmath>
#include <set>

using namespace cpc_test;
using cores::cpc::Model;
using Code = std::vector<std::uint8_t>;

namespace {

constexpr std::array<std::uint8_t, 17> kUnlock = {0xFF, 0x00, 0xFF, 0x77, 0xB3, 0x51, 0xA8, 0xD4, 0x62,
                                                  0x39, 0x9C, 0x46, 0x2B, 0x15, 0x8A, 0xCD, 0xEE};

void emit(Code& c, std::initializer_list<int> bytes) {
  for (const int b : bytes) {
    c.push_back(static_cast<std::uint8_t>(b));
  }
}
void emit_unlock(Code& c) {
  emit(c, {0x01, 0x00, 0xBC});  // LD BC,&BC00
  for (const auto b : kUnlock) {
    emit(c, {0x3E, b, 0xED, 0x79});  // LD A,n : OUT (C),A
  }
}
void emit_page_in(Code& c) { emit(c, {0x01, 0xB8, 0x7F, 0xED, 0x49}); }
void emit_store(Code& c, int addr, int v) { emit(c, {0x3E, v, 0x32, addr & 0xFF, addr >> 8}); }
void emit_halt(Code& c) { emit(c, {0x18, 0xFE}); }  // JR $
void emit_crtc(Code& c, std::initializer_list<std::pair<int, int>> regs) {
  for (const auto& [r, v] : regs) {
    emit(c, {0x01, r, 0xBC, 0xED, 0x49, 0x01, v, 0xBD, 0xED, 0x49});
  }
}
// A standard 50 Hz frame, its screen at &C000.
const std::initializer_list<std::pair<int, int>> kStandard = {{0, 63}, {1, 40}, {2, 46},  {3, 0x8E},  {4, 38}, {5, 0},
                                                              {6, 25}, {7, 30}, {9, 7},  {12, 0x30}, {13, 0}};

// A program at offset `at` of a 16K bank, the rest zero.
struct Bank {
  Code code = Code(0x4000, 0);
  std::size_t pc = 0;
  void put(std::initializer_list<int> bytes) {
    for (const int b : bytes) {
      code[pc++] = static_cast<std::uint8_t>(b);
    }
  }
  void put(const Code& bytes) {
    for (const auto b : bytes) {
      code[pc++] = b;
    }
  }
};

} // namespace

TEST_CASE("CPC ASIC: the unlock then a palette write sets the pen", "[amstradcpc][asic]") {
  Code c{0xF3};
  emit_unlock(c);
  emit_page_in(c);
  emit_store(c, 0x6400, 0xF0);  // pen 0: red in the even byte's high nibble
  emit_store(c, 0x6401, 0x00);
  emit_halt(c);
  auto m = run_cart(c);
  CHECK(m->asic_->ever_unlocked);
  CHECK(m->ga.pen_argb(0) == 0xFFFF0000u);
}

TEST_CASE("CPC ASIC: the sequence with another STATE locks it again", "[amstradcpc][asic]") {
  Code c{0xF3};
  emit_unlock(c);
  emit(c, {0x01, 0x00, 0xBC});
  for (std::size_t i = 0; i < 15; ++i) {
    emit(c, {0x3E, kUnlock[i], 0xED, 0x79});
  }
  emit(c, {0x3E, 0xA5, 0xED, 0x79});
  emit_halt(c);
  auto m = run_cart(c);
  CHECK(m->asic_->ever_unlocked);
  CHECK_FALSE(m->asic_->unlocked);
}

TEST_CASE("CPC ASIC: four-bit cells read back without their upper nibble", "[amstradcpc][asic]") {
  Code c{0xF3};
  emit_unlock(c);
  emit_page_in(c);
  emit_store(c, 0x4000, 0xF7);
  emit_store(c, 0x6400, 0xF7);
  emit_store(c, 0x6401, 0xF7);
  for (const auto& [from, to] : {std::pair{0x4000, 0x8000}, std::pair{0x6400, 0x8001}, std::pair{0x6401, 0x8002}}) {
    emit(c, {0x3A, from & 0xFF, from >> 8, 0x32, to & 0xFF, to >> 8});
  }
  emit_halt(c);
  auto m = run_cart(c);
  CHECK(m->peek(0x8000) == 0x07);  // a sprite pixel is four bits
  CHECK(m->peek(0x8001) == 0xF7);  // the palette's even byte is eight
  CHECK(m->peek(0x8002) == 0x07);  // the odd byte is green alone
}

TEST_CASE("CPC ASIC: the palette decodes red, blue and green from their own nibbles", "[amstradcpc][asic]") {
  Code c{0xF3};
  emit_unlock(c);
  emit_page_in(c);
  emit_store(c, 0x6400, 0x0F);
  emit_store(c, 0x6401, 0x0F);
  emit_store(c, 0x6402, 0x80);
  emit_store(c, 0x6403, 0x00);
  emit_store(c, 0x6420, 0x0F);  // the border is entry 16
  emit_store(c, 0x6421, 0x00);
  emit_halt(c);
  auto m = run_cart(c);
  CHECK(m->ga.pen_argb(0) == 0xFF00FFFFu);
  CHECK(m->ga.pen_argb(1) == 0xFF880000u);
  CHECK(m->ga.pen_argb(16) == 0xFF0000FFu);
}

TEST_CASE("CPC ASIC: without the sequence, or with it wrong, nothing unlocks", "[amstradcpc][asic]") {
  {
    Code c{0xF3};
    emit_page_in(c);  // RMR2 while locked: ignored
    emit_store(c, 0x6400, 0xF0);
    emit_store(c, 0x6401, 0x00);
    emit_halt(c);
    auto m = run_cart(c);
    CHECK_FALSE(m->asic_->ever_unlocked);
    CHECK(m->ga.pen_argb(0) != 0xFFFF0000u);
  }
  {
    Code c{0xF3, 0x01, 0x00, 0xBC};
    for (std::size_t i = 0; i < kUnlock.size() - 2; ++i) {
      emit(c, {0x3E, kUnlock[i], 0xED, 0x79});
    }
    emit(c, {0x3E, 0xCC, 0xED, 0x79, 0x3E, 0xEE, 0xED, 0x79});  // STATE 204, one short of 205
    emit_halt(c);
    CHECK_FALSE(run_cart(c)->asic_->ever_unlocked);
  }
  {
    Code c{0xF3, 0x01, 0x00, 0xBC};
    for (const auto b : kUnlock) {
      emit(c, {0x3E, b == 0x51 ? 0x52 : b, 0xED, 0x79});
    }
    emit_halt(c);
    CHECK_FALSE(run_cart(c)->asic_->ever_unlocked);
  }
}

TEST_CASE("CPC ASIC: the classic INKR still sets colours on a Plus", "[amstradcpc][asic]") {
  Code c{0xF3, 0x01, 0x00, 0x7F, 0x3E, 0x00, 0xED, 0x79, 0x3E, 0x46, 0xED, 0x79};
  emit_halt(c);
  auto m = run_cart(c);
  CHECK((m->ga.pen_argb(0) & 0x00FFFFFFu) != 0);
}

TEST_CASE("CPC ASIC: a countdown, or a second zero, before the sequence still unlocks", "[amstradcpc][asic]") {
  {
    Code c{0xF3, 0x01, 0x00, 0xBC};
    for (int n = 0x0F; n >= 0; --n) {
      emit(c, {0x3E, n, 0xED, 0x79});
    }
    for (const auto b : kUnlock) {
      emit(c, {0x3E, b, 0xED, 0x79});
    }
    emit_halt(c);
    CHECK(run_cart(c, 20)->asic_->ever_unlocked);  // Dick Tracy
  }
  {
    Code c{0xF3, 0x01, 0x00, 0xBC};
    emit(c, {0x3E, 0xFF, 0xED, 0x79, 0x3E, 0x00, 0xED, 0x79});
    for (std::size_t i = 1; i < kUnlock.size(); ++i) {
      emit(c, {0x3E, kUnlock[i], 0xED, 0x79});
    }
    emit_halt(c);
    CHECK(run_cart(c, 20)->asic_->ever_unlocked);  // Switchblade
  }
}

TEST_CASE("CPC ASIC: Longshot's detection finds the ASIC", "[amstradcpc][asic]") {
  for (const auto model : {Model::Gx4000, Model::Cpc6128Plus, Model::Cpc464Plus}) {
    Code c{0xF3};
    emit_unlock(c);
    emit(c, {0x01, 0xC0, 0x7F, 0xED, 0x49, 0x21, 0x00, 0x40, 0x11, 0xA0, 0xB8, 0x3E, 123, 0x77, 0xED, 0x51, 0xAF,
             0x77, 0xED, 0x59, 0x7E, 0x32, 0x00, 0x80});
    emit_halt(c);
    auto m = boot_cart(c, model);
    frames(*m, 2);
    CHECK(m->peek(0x8000) == 123);
  }
}

namespace {

Code raster_program(int pri, int ivr, bool im2) {
  Bank b;
  b.put({0xF3, 0xC3, 0x00, 0x01});
  const Code handler = {0xF5, 0x3A, 0x00, 0x80, 0x3C, 0x32, 0x00, 0x80, 0xF1, 0xFB, 0xED, 0x4D};
  b.pc = 0x38;
  b.put(handler);
  b.pc = 0x60;
  b.put(handler);
  b.pc = 0x100;
  b.put({0x31, 0xF0, 0xBF});
  Code regs;
  emit_crtc(regs, kStandard);
  b.put(regs);
  Code unlock;
  emit_unlock(unlock);
  b.put(unlock);
  b.put({0x01, 0xB8, 0x7F, 0xED, 0x49, 0x3E, ivr, 0x32, 0x05, 0x68, 0x3E, pri, 0x32, 0x00, 0x68, 0xAF, 0x32, 0x00, 0x80});
  if (im2) {
    const int vector = (ivr & 0xF8) | 0x06;
    b.put({0x21, 0x60, 0x00, 0x22, vector, 0x90, 0x3E, 0x90, 0xED, 0x47, 0xED, 0x5E});
  } else {
    b.put({0xED, 0x56});
  }
  b.put({0xFB, 0x18, 0xFE});
  return b.code;
}

} // namespace

TEST_CASE("CPC ASIC: PRI gives one interrupt a frame, and does not wrap at row 32", "[amstradcpc][asic]") {
  constexpr int kFrames = 30;
  const int classic = run_cart(raster_program(0, 0, false), kFrames)->peek(0x8000);
  const int with_pri = run_cart(raster_program(100, 0, false), kFrames)->peek(0x8000);
  CHECK(with_pri >= kFrames - 3);
  CHECK(with_pri <= kFrames + 1);
  CHECK(classic >= 6 * (kFrames - 3));  // without PRI, the Gate Array's six a frame
  CHECK(classic <= 6 * (kFrames + 1));
  const int pri2 = run_cart(raster_program(2, 0, false), kFrames)->peek(0x8000);
  CHECK(pri2 >= kFrames - 3);
  CHECK(pri2 <= kFrames + 1);
}

TEST_CASE("CPC ASIC: the raster interrupt supplies IVR's vector", "[amstradcpc][asic]") {
  CHECK(run_cart(raster_program(100, 0x50, true), 20)->peek(0x8000) >= 15);
}

namespace {

int white_rows_with_split(int splt) {
  Bank b;
  b.put({0xF3, 0x31, 0xF0, 0xBF});
  Code regs;
  emit_crtc(regs, kStandard);
  b.put(regs);
  b.put({0x01, 0x89, 0x7F, 0xED, 0x49});
  b.put({0x01, 0x00, 0x7F, 0xED, 0x49, 0x0E, 0x54, 0xED, 0x49});
  b.put({0x01, 0x03, 0x7F, 0xED, 0x49, 0x0E, 0x4B, 0xED, 0x49});
  b.put({0x01, 0x10, 0x7F, 0xED, 0x49, 0x0E, 0x54, 0xED, 0x49});
  b.put({0x21, 0x00, 0x40, 0x11, 0x01, 0x40, 0x01, 0xFF, 0x3F, 0x36, 0xFF, 0xED, 0xB0});
  Code unlock;
  emit_unlock(unlock);
  b.put(unlock);
  b.put({0x01, 0xB8, 0x7F, 0xED, 0x49, 0x3E, 0x10, 0x32, 0x02, 0x68, 0x3E, 0x00, 0x32, 0x03, 0x68, 0x3E, splt, 0x32,
         0x01, 0x68, 0x01, 0xA0, 0x7F, 0xED, 0x49, 0x18, 0xFE});
  auto m = run_cart(b.code, 10);
  const auto& pic = m->monitor.picture();
  const int w = m->monitor.width(), h = m->monitor.height();
  int rows = 0;
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const auto c = pic[static_cast<std::size_t>(y * w + x)];
      if (((c >> 16) & 0xFF) > 0xC0 && ((c >> 8) & 0xFF) > 0xC0 && (c & 0xFF) > 0xC0) {
        ++rows;
        break;
      }
    }
  }
  return rows;
}

} // namespace

TEST_CASE("CPC ASIC: the split screen starts the next line at SSA", "[amstradcpc][asic]") {
  const int none = white_rows_with_split(0), at40 = white_rows_with_split(40), at80 = white_rows_with_split(80);
  INFO("no split " << none << ", at 40 " << at40 << ", at 80 " << at80);
  CHECK(none == 0);
  CHECK(at40 > 0);
  CHECK(at80 > 0);
  CHECK(at80 < at40);
  const double per_line = (at40 - at80) / 40.0;
  CHECK(per_line > 0.5);
  CHECK(per_line < 3.0);
}

namespace {

std::int64_t pri_handler_entry(int r2, int r3) {
  Bank b;
  b.put({0xC3, 0x40, 0x00});
  b.pc = 0x38;
  b.put({0x00, 0x18, 0xFE});
  b.pc = 0x40;
  b.put({0xF3, 0x31, 0xF0, 0xBF});
  Code regs;
  emit_crtc(regs, {{0, 63}, {1, 40}, {2, r2}, {3, r3}, {4, 38}, {5, 0}, {6, 25}, {7, 30}, {9, 7}, {12, 0x30}, {13, 0}});
  b.put(regs);
  Code unlock;
  emit_unlock(unlock);
  b.put(unlock);
  b.put({0x01, 0xB8, 0x7F, 0xED, 0x49, 0x3E, 40, 0x32, 0x00, 0x68, 0xED, 0x56, 0xFB, 0x18, 0xFE});
  auto m = boot_cart(b.code);
  std::int64_t entry = -1;
  on_exec(*m, 0x38, [&](std::int64_t t) {
    if (entry < 0) {
      entry = t;
    }
  });
  for (int i = 0; i < 3 && entry < 0; ++i) {
    frames(*m, 1, false);
  }
  return entry;
}

} // namespace

TEST_CASE("CPC ASIC: PRI fires at once when an HSYNC carries into its line", "[amstradcpc][asic]") {
  const auto normal = pri_handler_entry(46, 0x8E), wrapped = pri_handler_entry(60, 0x88);
  REQUIRE(normal > 0);
  REQUIRE(wrapped > 0);
  const double earlier = static_cast<double>(normal - wrapped) / 4.0;
  INFO("earlier by " << earlier << " us");
  CHECK(earlier > 40);
  CHECK(earlier < 52);
}

namespace {

std::uint32_t flickering_border(bool blend) {
  Code c{0xF3};
  emit_crtc(c, kStandard);
  emit(c, {0x01, 0x10, 0x7F, 0xED, 0x49, 0x06, 0xF5, 0xED, 0x78, 0x1F, 0x30, 0xFB, 0x01, 0x54, 0x7F, 0xED,
           0x49, 0x06, 0xF5, 0xED, 0x78, 0x1F, 0x38, 0xFB, 0x06, 0xF5, 0xED, 0x78, 0x1F, 0x30, 0xFB, 0x01,
           0x4B, 0x7F, 0xED, 0x49, 0x06, 0xF5, 0xED, 0x78, 0x1F, 0x38, 0xFB, 0x18, 0xD8});
  auto m = boot_cart(c);
  m->monitor.set_blend_frames(blend);
  frames(*m, 8);
  const int w = m->monitor.width(), h = m->monitor.height();
  return m->monitor.picture()[static_cast<std::size_t>((h / 12) * w + w / 2)] & 0xFFFFFFu;
}

int monitor_vsync_clocks(int r2, int r3) {
  Code c{0xF3};
  emit_crtc(c, {{0, 63}, {1, 40}, {2, r2}, {3, r3}, {4, 38}, {5, 0}, {6, 25}, {7, 30}, {9, 7}, {12, 0x30}, {13, 0}});
  emit_halt(c);
  return run_cart(c, 6)->ga.last_frame_monitor_vsync_clocks;
}

} // namespace

TEST_CASE("CPC: blending averages consecutive frames", "[amstradcpc][asic]") {
  const auto plain = flickering_border(false), blended = flickering_border(true);
  INFO(std::hex << plain << " " << blended);
  CHECK((plain == 0 || plain > 0xF00000u));
  const auto r = blended >> 16;
  CHECK(r > 0x60);
  CHECK(r < 0xA0);
}

TEST_CASE("CPC ASIC: the monitor's VSYNC needs the CRTC's", "[amstradcpc][asic]") {
  CHECK(monitor_vsync_clocks(40, 0x2D) == 11 * 16);   // R3h = 2: from the end of C9 = 1's HSYNC to C0 = 0
  CHECK(monitor_vsync_clocks(40, 0x8D) == 4 * 64 * 16);  // R3h = 8 covers the whole four-line window
}

TEST_CASE("CPC ASIC: the analogue inputs read their idle values", "[amstradcpc][asic]") {
  Code c{0xF3};
  emit_unlock(c);
  emit_page_in(c);
  emit(c, {0x21, 0x08, 0x68, 0x11, 0x00, 0x80, 0x01, 0x08, 0x00, 0xED, 0xB0});
  emit_halt(c);
  auto m = run_cart(c);
  constexpr std::array<int, 8> kExpected = {0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x00, 0x3F, 0x00};
  for (int i = 0; i < 8; ++i) {
    CHECK(m->peek(static_cast<std::uint16_t>(0x8000 + i)) == kExpected[static_cast<std::size_t>(i)]);
  }
}

TEST_CASE("CPC ASIC: RMR2 moves the lower ROM", "[amstradcpc][asic]") {
  for (const auto& [rmr2, slot] : {std::pair{0xA8, 0x4000}, std::pair{0xB0, 0x8000}}) {
    Code routine{0x01, static_cast<std::uint8_t>(rmr2), 0x7F, 0xED, 0x49, 0x3A, 0x00, 0x00, 0x32, 0x00, 0xC1, 0x3A,
                 static_cast<std::uint8_t>(slot & 0xFF), static_cast<std::uint8_t>(slot >> 8), 0x32, 0x01, 0xC1, 0x18, 0xFE};
    Code c{0xF3};
    emit_unlock(c);
    emit(c, {0x01, 0x88, 0x7F, 0xED, 0x49});
    const auto copy_at = c.size();
    emit(c, {0x21, 0x00, 0x00, 0x11, 0x00, 0xC0, 0x01, static_cast<int>(routine.size()), 0x00, 0xED, 0xB0, 0xC3, 0x00, 0xC0});
    const auto routine_at = c.size();
    c.insert(c.end(), routine.begin(), routine.end());
    c[copy_at + 1] = static_cast<std::uint8_t>(routine_at & 0xFF);
    c[copy_at + 2] = static_cast<std::uint8_t>(routine_at >> 8);
    auto m = run_cart(c);
    CHECK(m->peek(0xC100) == 0x00);  // with the ROM moved away, &0000 reads RAM
    CHECK(m->peek(0xC101) == 0xF3);  // and the ROM is at the slot
  }
}

namespace {

Box first_white(int sscr, bool stripes) {
  Bank b;
  b.put({0xF3, 0x31, 0xF0, 0xBF});
  Code regs;
  emit_crtc(regs, kStandard);
  b.put(regs);
  b.put({0x01, 0x8A, 0x7F, 0xED, 0x49});
  b.put({0x01, 0x00, 0x7F, 0xED, 0x49, 0x0E, 0x54, 0xED, 0x49});
  b.put({0x01, 0x01, 0x7F, 0xED, 0x49, 0x0E, 0x4B, 0xED, 0x49});
  b.put({0x01, 0x10, 0x7F, 0xED, 0x49, 0x0E, 0x54, 0xED, 0x49});
  if (stripes) {
    b.put({0x21, 0x00, 0xC0, 0x11, 0x01, 0xC0, 0x01, 0xFF, 0x3F, 0x36, 0x80, 0xED, 0xB0});
  } else {
    b.put({0x21, 0x00, 0xC0, 0x11, 0x01, 0xC0, 0x01, 0xFF, 0x3F, 0x36, 0x00, 0xED, 0xB0});
    b.put({0x21, 0x00, 0xD0, 0x11, 0x01, 0xD0, 0x01, 0xFF, 0x07, 0x36, 0xFF, 0xED, 0xB0});
  }
  Code unlock;
  emit_unlock(unlock);
  b.put(unlock);
  b.put({0x01, 0xB8, 0x7F, 0xED, 0x49, 0x3E, sscr, 0x32, 0x04, 0x68, 0x18, 0xFE});
  return white_box(*run_cart(b.code, 30));
}

std::optional<Box> sprite_box(int sx, int sy, int mag) {
  Bank b;
  b.put({0xF3, 0x31, 0xF0, 0xBF});
  Code regs;
  emit_crtc(regs, kStandard);
  b.put(regs);
  b.put({0x01, 0x89, 0x7F, 0xED, 0x49});
  b.put({0x01, 0x00, 0x7F, 0xED, 0x49, 0x0E, 0x54, 0xED, 0x49});
  b.put({0x01, 0x10, 0x7F, 0xED, 0x49, 0x0E, 0x54, 0xED, 0x49});
  Code unlock;
  emit_unlock(unlock);
  b.put(unlock);
  b.put({0x01, 0xB8, 0x7F, 0xED, 0x49});
  b.put({0x21, 0x00, 0x40, 0x11, 0x01, 0x40, 0x01, 0xFF, 0x00, 0x36, 0x01, 0xED, 0xB0});
  b.put({0x3E, 0xFF, 0x32, 0x22, 0x64, 0x3E, 0x0F, 0x32, 0x23, 0x64});
  b.put({0x3E, sx & 0xFF, 0x32, 0x00, 0x60, 0x3E, sx >> 8, 0x32, 0x01, 0x60});
  b.put({0x3E, sy & 0xFF, 0x32, 0x02, 0x60, 0x3E, sy >> 8, 0x32, 0x03, 0x60});
  b.put({0x3E, mag, 0x32, 0x04, 0x60, 0x18, 0xFE});
  const auto box = white_box(*run_cart(b.code, 30));
  return box.w == 0 ? std::nullopt : std::optional<Box>(box);
}

} // namespace

TEST_CASE("CPC ASIC: soft scroll shifts the picture right, extends the border, moves it up", "[amstradcpc][asic]") {
  const int x0 = first_white(0x00, true).x;
  CHECK(first_white(0x03, true).x == x0 + 3);
  CHECK(first_white(0x05, true).x == x0 + 5);
  CHECK(first_white(0x80, true).x == x0 + 16);  // the first character is border
  const int y0 = first_white(0x00, false).y;
  CHECK(first_white(0x20, false).y == y0 - 4);  // two scanlines, two rows each
}

TEST_CASE("CPC ASIC: a sprite has its programmed size and position", "[amstradcpc][asic]") {
  const auto x1 = sprite_box(64, 40, 0b0101), x2 = sprite_box(64, 40, 0b1010), moved = sprite_box(80, 40, 0b0101),
             hidden = sprite_box(64, 40, 0b0100);
  REQUIRE(x1);
  CHECK(x1->w == 16);
  CHECK(x1->h == 32);
  REQUIRE(x2);
  CHECK(x2->w == 32);
  CHECK(x2->h == 64);
  CHECK(x1->x == x2->x);
  REQUIRE(moved);
  CHECK(moved->x == x1->x + 16);
  CHECK(moved->y == x1->y);
  CHECK_FALSE(hidden.has_value());
}

namespace {

Code dma_program(std::initializer_list<int> list, int prescale, bool select_psg7) {
  Bank b;
  b.put({0xF3, 0xC3, 0x00, 0x01});
  b.pc = 0x38;
  b.put({0xF5, 0x3A, 0x0F, 0x6C, 0xCB, 0x7F, 0x20, 0x07, 0x3A, 0x00, 0x90, 0x3C, 0x32, 0x00, 0x90, 0xF1, 0xFB, 0xED, 0x4D});
  b.pc = 0x100;
  b.put({0x31, 0xF0, 0xBF});
  Code regs;
  emit_crtc(regs, kStandard);
  b.put(regs);
  if (select_psg7) {
    b.put({0x01, 0x82, 0xF7, 0xED, 0x49, 0x01, 0x07, 0xF4, 0xED, 0x49, 0x01, 0xC0, 0xF6, 0xED, 0x49, 0x01, 0x00, 0xF6, 0xED, 0x49});
  }
  int i = 0;
  for (const int w : list) {
    b.put({0x3E, w & 0xFF, 0x32, i * 2, 0x80, 0x3E, w >> 8, 0x32, i * 2 + 1, 0x80});
    ++i;
  }
  b.put({0xAF, 0x32, 0x00, 0x90});
  Code unlock;
  emit_unlock(unlock);
  b.put(unlock);
  b.put({0x01, 0xB8, 0x7F, 0xED, 0x49, 0x3E, 0x00, 0x32, 0x05, 0x68, 0x3E, 0x00, 0x32, 0x00, 0x6C, 0x3E, 0x80, 0x32,
         0x01, 0x6C, 0x3E, prescale, 0x32, 0x02, 0x6C, 0x3E, 0x01, 0x32, 0x0F, 0x6C, 0xED, 0x56, 0xFB, 0x18, 0xFE});
  return b.code;
}

} // namespace

TEST_CASE("CPC ASIC: DMA writes the PSG behind the CPU's back", "[amstradcpc][asic]") {
  auto m = run_cart(dma_program({0x080B, 0x4020}, 0, true), 5);
  CHECK(m->ay.registers()[8] == 11);      // LOAD R8,&0B
  CHECK(m->ay.selected_register() == 7);  // the CPU's selection survives
  CHECK((m->asic_->dcsr() & 0x01) == 0);  // STOP clears the enable
}

TEST_CASE("CPC ASIC: DMA's interrupt and pause follow the prescaler", "[amstradcpc][asic]") {
  constexpr int kFrames = 20;
  const int fast = run_cart(dma_program({0x2FFF, 0x4010, 0x104D, 0x4001}, 0, false), kFrames)->peek(0x9000);
  const int slow = run_cart(dma_program({0x2FFF, 0x4010, 0x104D, 0x4001}, 1, false), kFrames)->peek(0x9000);
  INFO("prescaler 0: " << fast << ", prescaler 1: " << slow);
  const double expected = kFrames * 312.0 / 79;
  CHECK(std::abs(fast - expected) <= 6);
  CHECK(std::abs(slow * 2 - fast) <= 8);
}

TEST_CASE("CPC ASIC: a classic machine has none", "[amstradcpc][asic]") {
  Code c{0xF3};
  emit_unlock(c);
  emit_halt(c);
  auto m = boot_cart(c, Model::Cpc6128);
  frames(*m, 2);
  CHECK(m->asic_ == nullptr);
}

// ---- the Gate Array ----

TEST_CASE("CPC Gate Array: the 32 hardware inks are the 27 colours, black at 20", "[amstradcpc][gatearray]") {
  // the measured palette differs a little between an ink and its duplicate, so the colours are compared
  // at the Gate Array's three levels
  auto m = make_machine(Model::Cpc6128);
  std::set<std::uint32_t> colours;
  std::uint32_t black = 1;
  const auto level = [](std::uint32_t v) { return v < 64 ? 0u : v < 192 ? 1u : 2u; };
  for (int ink = 0; ink < 32; ++ink) {
    m->write_port(0x7F00, 0x00);
    m->write_port(0x7F00, static_cast<std::uint8_t>(0x40 | ink));
    const auto c = m->ga.pen_argb(0);
    colours.insert(level((c >> 16) & 0xFF) * 9 + level((c >> 8) & 0xFF) * 3 + level(c & 0xFF));
    if (ink == 20) {
      black = c & 0xFFFFFF;
    }
  }
  CHECK(colours.size() == 27);
  CHECK(black < 0x080808);
}

namespace {

std::vector<int> interrupt_gaps(const Code& main, std::initializer_list<std::pair<int, int>> frame, int n = 8) {
  Bank b;
  b.put({0xC3, 0x40, 0x00});
  b.pc = 0x38;
  b.put({0xC9});  // RET, leaving interrupts disabled
  b.pc = 0x40;
  b.put({0xF3, 0x31, 0xF0, 0xBF, 0xED, 0x56});
  Code regs;
  emit_crtc(regs, frame);
  b.put(regs);
  b.put(main);
  auto m = boot_cart(b.code, Model::Cpc6128);
  std::vector<std::int64_t> entries;
  on_exec(*m, 0x38, [&](std::int64_t t) { entries.push_back(t); });
  frames(*m, n, false);
  std::vector<int> gaps;
  for (std::size_t i = 1; i < entries.size(); ++i) {
    gaps.push_back(static_cast<int>(std::lround(static_cast<double>(entries[i] - entries[i - 1]) / 256.0)));
  }
  return gaps;
}

std::string join(const std::vector<int>& v) {
  std::string s;
  for (const int x : v) {
    s += std::to_string(x) + ",";
  }
  return s;
}

} // namespace

TEST_CASE("CPC Gate Array: a late acknowledge clears R52's bit 5", "[amstradcpc][gatearray]") {
  const Code main = {0x06, 0xF5, 0xED, 0x78, 0x1F, 0x30, 0xFB, 0xFB, 0x76, 0x01, 0x49, 0x03, 0x0B, 0x78, 0xB1, 0x20,
                     0xFB, 0xFB, 0x00, 0xFB, 0x76, 0x06, 0xF5, 0xED, 0x78, 0x1F, 0x38, 0xFB, 0x18, 0xE1};
  const auto gaps =
      interrupt_gaps(main, {{0, 63}, {1, 40}, {2, 46}, {3, 0x8E}, {4, 38}, {5, 0}, {6, 25}, {7, 30}, {9, 7}});
  INFO(join(gaps));
  CHECK(std::any_of(gaps.begin(), gaps.end(), [](int g) { return g >= 42 && g <= 46; }));
  CHECK_FALSE(std::any_of(gaps.begin(), gaps.end(), [](int g) { return g >= 10 && g <= 14; }));
}

TEST_CASE("CPC Gate Array: VSYNC raises an interrupt only from bit 5", "[amstradcpc][gatearray]") {
  const Code wait = {0xFB, 0x76, 0x18, 0xFC};
  const auto g300 =
      interrupt_gaps(wait, {{0, 63}, {1, 40}, {2, 46}, {3, 0x8E}, {4, 36}, {5, 4}, {6, 25}, {7, 30}, {9, 7}});
  const auto g280 =
      interrupt_gaps(wait, {{0, 63}, {1, 40}, {2, 46}, {3, 0x8E}, {4, 34}, {5, 0}, {6, 25}, {7, 30}, {9, 7}});
  INFO("300: " << join(g300) << " 280: " << join(g280));
  CHECK(std::find(g300.begin(), g300.end(), 40) != g300.end());
  CHECK(std::find(g280.begin(), g280.end(), 72) != g280.end());
  CHECK(std::find(g280.begin(), g280.end(), 20) == g280.end());
}

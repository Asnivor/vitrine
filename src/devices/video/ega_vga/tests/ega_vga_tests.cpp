// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/ega_vga/ega_vga.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr int kBorder = 8; // round the picture, in dots and in lines
constexpr int kTop = 6;
constexpr std::int64_t kDot = 10;

// The registers of a mode, in the order of the BIOS's parameter tables.
struct Mode {
  std::uint8_t misc;
  std::array<std::uint8_t, 4> sequencer; // from 1 on
  std::array<std::uint8_t, 25> crtc;
  std::array<std::uint8_t, 9> graphics;
  std::uint8_t attribute_mode;
};

// The IBM VGA's tables for modes 13h, 12h and 3 (PS/2 Hardware Interface Technical Reference).
constexpr Mode kMode13{0x63,
                       {0x01, 0x0F, 0x00, 0x0E},
                       {0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0xBF, 0x1F, 0x00, 0x41, 0x00, 0x00, 0x00,
                        0x00, 0x00, 0x00, 0x9C, 0x8E, 0x8F, 0x28, 0x40, 0x96, 0xB9, 0xA3, 0xFF},
                       {0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x05, 0x0F, 0xFF},
                       0x41};
constexpr Mode kMode12{0xE3,
                       {0x01, 0x0F, 0x00, 0x06},
                       {0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0x0B, 0x3E, 0x00, 0x40, 0x00, 0x00, 0x00,
                        0x00, 0x00, 0x00, 0xEA, 0x8C, 0xDF, 0x28, 0x00, 0xE7, 0x04, 0xE3, 0xFF},
                       {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x0F, 0xFF},
                       0x01};
constexpr Mode kMode3{0x67,
                      {0x00, 0x03, 0x00, 0x02},
                      {0x5F, 0x4F, 0x50, 0x82, 0x55, 0x81, 0xBF, 0x1F, 0x00, 0x4F, 0x0D, 0x0E, 0x00,
                       0x00, 0x00, 0x00, 0x9C, 0x8E, 0x8F, 0x28, 0x1F, 0x96, 0xB9, 0xA3, 0xFF},
                      {0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x0E, 0x00, 0xFF},
                      0x0C};

// The IBM EGA's for modes 10h and 0Eh.
constexpr Mode kEga350{0xA7,
                       {0x01, 0x0F, 0x00, 0x06},
                       {0x5B, 0x4F, 0x53, 0x37, 0x52, 0x00, 0x6C, 0x1F, 0x00, 0x00, 0x00, 0x00, 0x00,
                        0x00, 0x00, 0x00, 0x5E, 0x2B, 0x5D, 0x28, 0x0F, 0x5F, 0x0A, 0xE3, 0xFF},
                       {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x0F, 0xFF},
                       0x01};
constexpr Mode kEga200{0x23,
                       {0x01, 0x0F, 0x00, 0x06},
                       {0x70, 0x4F, 0x59, 0x2D, 0x5E, 0x06, 0x04, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00,
                        0x00, 0x00, 0x00, 0xE0, 0x23, 0xC7, 0x28, 0x00, 0xDF, 0xEF, 0xE3, 0xFF},
                       {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x0F, 0xFF},
                       0x01};

EgaVga::Config config(EgaVga::Kind kind) {
  EgaVga::Config result;
  result.kind = kind;
  result.dot_ticks.fill(kDot);
  return result;
}

struct Bench {
  explicit Bench(EgaVga::Kind kind = EgaVga::Kind::kVga) : Bench(config(kind)) {}
  explicit Bench(const EgaVga::Config& wanted) : card(wanted) {
    for (int index = 0; index < 256; ++index) {
      card.write_port(0x3C8, static_cast<std::uint8_t>(index));
      card.write_port(0x3C9, static_cast<std::uint8_t>(index & 63));
      card.write_port(0x3C9, static_cast<std::uint8_t>(index >> 6));
      card.write_port(0x3C9, 0);
    }
  }
  void indexed(int port, int index, int value) {
    card.write_port(port, static_cast<std::uint8_t>(index));
    card.write_port(port + 1, static_cast<std::uint8_t>(value));
  }
  void attribute(int index, int value) {
    (void)card.read_port(0x3DA);
    card.write_port(0x3C0, static_cast<std::uint8_t>(index));
    card.write_port(0x3C0, static_cast<std::uint8_t>(value));
    card.write_port(0x3C0, 0x20);
  }
  void set(const Mode& mode) {
    card.write_port(0x3C2, mode.misc);
    for (std::size_t i = 0; i < mode.sequencer.size(); ++i) {
      indexed(0x3C4, static_cast<int>(i) + 1, mode.sequencer[i]);
    }
    indexed(0x3D4, 0x11, 0);
    for (std::size_t i = 0; i < mode.crtc.size(); ++i) {
      indexed(0x3D4, static_cast<int>(i), mode.crtc[i]);
    }
    for (std::size_t i = 0; i < mode.graphics.size(); ++i) {
      indexed(0x3CE, static_cast<int>(i), mode.graphics[i]);
    }
    for (int i = 0; i < 16; ++i) {
      attribute(i, i);
    }
    attribute(0x10, mode.attribute_mode);
    attribute(0x11, 0);
    attribute(0x12, 15);
    attribute(0x13, mode.attribute_mode == 0x0C ? 8 : 0);
    attribute(0x14, 0);
  }
  void draw() {
    time += 3 * card.field_ticks();
    card.run_to(time);
  }
  // A dot's colour as the number that Bench gave it in the palette.
  [[nodiscard]] int dot(int x, int y) const {
    const std::uint32_t color = card.video().row(kTop + y)[static_cast<std::size_t>(kBorder + x)];
    const int red = static_cast<int>(((color >> 16 & 255) * 63 + 127) / 255);
    const int green = static_cast<int>(((color >> 8 & 255) * 63 + 127) / 255);
    return red | green << 6;
  }

  EgaVga card;
  std::int64_t time = 0;
};

} // namespace

TEST_CASE("VGA: mode 13h shows a byte as two dots on two lines", "[ega_vga]") {
  Bench bench;
  bench.set(kMode13);
  bench.card.write_memory(0xA0000, 200);
  bench.card.write_memory(0xA0001, 17);
  bench.card.write_memory(0xA0000 + 320 * 199 + 319, 99);
  bench.draw();
  CHECK(bench.card.video().width == 640 + 2 * kBorder);
  CHECK(bench.card.video().height == 400 + 2 * kTop);
  CHECK(bench.dot(0, 0) == 200);
  CHECK(bench.dot(1, 1) == 200);
  CHECK(bench.dot(2, 0) == 17);
  CHECK(bench.dot(4, 0) == 0);
  CHECK(bench.dot(0, 2) == 0);
  CHECK(bench.dot(639, 399) == 99);
  CHECK(bench.card.field_ticks() == kDot * 800 * 449);
  CHECK(bench.card.read_memory(0xA0001) == 17);
}

TEST_CASE("VGA: the palette can change from line to line", "[ega_vga]") {
  Bench bench;
  bench.set(kMode13);
  bench.draw();
  // Colour 0 is taken for the lower half when the beam gets there.
  const std::int64_t line = kDot * 800;
  bench.time += bench.card.field_ticks() - bench.time % bench.card.field_ticks();
  bench.card.run_to(bench.time + 200 * line);
  bench.card.write_port(0x3C8, 0);
  bench.card.write_port(0x3C9, 5);
  bench.card.write_port(0x3C9, 0);
  bench.card.write_port(0x3C9, 0);
  bench.card.run_to(bench.time + 420 * line);
  CHECK(bench.dot(0, 198) == 0);
  CHECK(bench.dot(0, 202) == 5);
}

TEST_CASE("VGA: without chain 4 there are four pages of 320 by 200", "[ega_vga]") {
  Bench bench;
  bench.set(kMode13);
  bench.indexed(0x3C4, 4, 0x06);
  bench.indexed(0x3D4, 0x14, 0x00);
  bench.indexed(0x3D4, 0x17, 0xE3);
  bench.indexed(0x3D4, 0x0C, 0x40); // the second page
  bench.indexed(0x3C4, 2, 0x04);
  bench.card.write_memory(0xA4000, 77);
  bench.draw();
  CHECK(bench.dot(4, 0) == 77);
  CHECK(bench.dot(2, 0) == 0);
  // Panning by a dot of the program's.
  bench.attribute(0x13, 2);
  bench.draw();
  CHECK(bench.dot(2, 0) == 77);
}

TEST_CASE("VGA: the write modes and latches of the planes", "[ega_vga]") {
  Bench bench;
  bench.set(kMode12);
  // Set and reset.
  bench.indexed(0x3CE, 0, 0x05);
  bench.indexed(0x3CE, 1, 0x0F);
  bench.indexed(0x3CE, 8, 0xF0);
  bench.card.write_memory(0xA0000, 0xFF);
  bench.draw();
  CHECK(bench.dot(0, 0) == 5);
  CHECK(bench.dot(3, 0) == 5);
  CHECK(bench.dot(4, 0) == 0);
  // Mode 1 copies four planes at once.
  bench.indexed(0x3CE, 5, 1);
  (void)bench.card.read_memory(0xA0000);
  bench.card.write_memory(0xA0000 + 80, 0);
  // Mode 2 takes a colour.
  bench.indexed(0x3CE, 5, 2);
  bench.indexed(0x3CE, 8, 0x01);
  (void)bench.card.read_memory(0xA0000);
  bench.card.write_memory(0xA0000, 0x0A);
  // Mode 3 has its mask from the processor.
  bench.indexed(0x3CE, 5, 3);
  bench.indexed(0x3CE, 8, 0xFF);
  bench.indexed(0x3CE, 0, 0x0C);
  (void)bench.card.read_memory(0xA0001);
  bench.card.write_memory(0xA0001, 0x80);
  bench.draw();
  CHECK(bench.dot(0, 1) == 5);
  CHECK(bench.dot(7, 0) == 10);
  CHECK(bench.dot(0, 0) == 5);
  CHECK(bench.dot(8, 0) == 12);
  CHECK(bench.dot(9, 0) == 0);
  // Reading by colour.
  bench.indexed(0x3CE, 5, 0x08);
  bench.indexed(0x3CE, 2, 5);
  bench.indexed(0x3CE, 7, 15);
  CHECK(bench.card.read_memory(0xA0000) == 0xF0);
}

TEST_CASE("VGA: the split screen starts at the first address and doesn't pan", "[ega_vga]") {
  Bench bench;
  bench.set(kMode12);
  bench.indexed(0x3D4, 0x0C, 0x40);
  bench.indexed(0x3D4, 0x18, 0x63); // after line 99
  bench.indexed(0x3D4, 0x07, 0x2E);
  bench.indexed(0x3D4, 0x09, 0x00);
  bench.indexed(0x3C4, 2, 1);
  bench.card.write_memory(0xA0000, 0x80);
  bench.card.write_memory(0xA4000, 0x10);
  bench.attribute(0x13, 3);
  bench.attribute(0x10, 0x21);
  bench.draw();
  CHECK(bench.dot(0, 0) == 1);
  CHECK(bench.dot(0, 99) == 0);
  CHECK(bench.dot(0, 100) == 1);
  CHECK(bench.dot(3, 100) == 0);
}

TEST_CASE("VGA: text has nine dots, a font in the third plane and a cursor", "[ega_vga]") {
  Bench bench;
  bench.set(kMode3);
  // The font, as the BIOS loads it.
  bench.indexed(0x3C4, 2, 4);
  bench.indexed(0x3C4, 4, 7);
  bench.indexed(0x3CE, 5, 0);
  bench.indexed(0x3CE, 6, 0);
  bench.card.write_memory(0xA0000 + 0x41 * 32, 0x81);
  bench.card.write_memory(0xA0000 + 0xC4 * 32, 0x81);
  bench.set(kMode3);
  bench.card.write_memory(0xB8000, 0x41);
  bench.card.write_memory(0xB8001, 0x1E);
  bench.card.write_memory(0xB8002, 0xC4);
  bench.card.write_memory(0xB8003, 0x07);
  bench.indexed(0x3D4, 0x0F, 2);
  bench.draw();
  CHECK(bench.card.video().width == 720 + 2 * kBorder);
  CHECK(bench.dot(0, 0) == 14);
  CHECK(bench.dot(1, 0) == 1);
  CHECK(bench.dot(7, 0) == 14);
  CHECK(bench.dot(8, 0) == 1); // the gap
  CHECK(bench.dot(9, 0) == 7);
  CHECK(bench.dot(17, 0) == 7); // a line's goes on
  CHECK(bench.card.read_memory(0xB8001) == 0x1E);
  CHECK(bench.card.peek_memory(0xB8002) == 0xC4);
  // The cursor, on lines 13 and 14, takes turns.
  int seen = 0;
  bench.indexed(0x3C4, 2, 3);
  bench.card.write_memory(0xB8005, 0x07);
  for (int field = 0; field < 16; ++field) {
    bench.time += bench.card.field_ticks();
    bench.card.run_to(bench.time);
    seen += bench.dot(18, 13) == 7 ? 1 : 0;
  }
  CHECK(seen == 8);
  CHECK(bench.dot(18, 12) == 0);
}

TEST_CASE("VGA: the status shows the retrace, and the interrupt comes with it", "[ega_vga]") {
  Bench bench;
  bench.set(kMode3);
  bench.indexed(0x3D4, 0x11, 0x0E); // and clears it
  bench.indexed(0x3D4, 0x11, 0x1E);
  int lines = 0;
  for (int line = 0; line < 449; ++line) {
    bench.time += kDot * 900;
    bench.card.run_to(bench.time);
    lines += (bench.card.read_port(0x3DA) & 0x08) != 0 ? 1 : 0;
  }
  CHECK(lines == 2);
  CHECK(bench.card.interrupt());
  CHECK((bench.card.read_port(0x3C2) & 0x80) != 0);
  bench.indexed(0x3D4, 0x11, 0x0E);
  CHECK_FALSE(bench.card.interrupt());
}

TEST_CASE("EGA: 350 lines have 64 colours and 200 have sixteen", "[ega_vga]") {
  Bench bench(EgaVga::Kind::kEga);
  EgaVga& card = bench.card;
  bench.set(kEga350);
  bench.attribute(1, 0x14); // red, and a third of green
  bench.indexed(0x3C4, 2, 1);
  card.write_memory(0xA0000, 0x80);
  bench.draw();
  const auto shown = [&] { return card.video().row(kTop)[kBorder] & 0xFFFFFF; };
  CHECK(shown() == 0xAA5500);
  CHECK(card.video().height == 350 + 2 * kTop);
  bench.set(kEga200);
  bench.attribute(1, 0x14);
  bench.draw();
  CHECK(card.video().height == 200 + 2 * kTop);
  CHECK(shown() == 0xFF5555);
  // The attribute controller answers at both of its addresses.
  (void)card.read_port(0x3DA);
  card.write_port(0x3C0, 0x01);
  card.write_port(0x3C1, 0x3F);
  card.write_port(0x3C0, 0x20);
  bench.draw();
  CHECK(shown() == 0xFFFFFF);
  // The registers can't be read, but for the cursor's and the start address.
  bench.indexed(0x3D4, 0x0E, 0x12);
  CHECK(card.read_port(0x3D5) == 0x12);
  card.write_port(0x3D4, 0x01);
  CHECK(card.read_port(0x3D5) == 0);
}

TEST_CASE("The EGA's memory gives the processor one cycle in five, or three", "[ega_vga]") {
  Bench bench(EgaVga::Kind::kEga);
  bench.indexed(0x3C4, 1, 0x01); // 80 columns
  CHECK(bench.card.processor_turn() == 16 * kDot);
  bench.indexed(0x3C4, 1, 0x0B); // 40, at half the clock
  CHECK(bench.card.processor_turn() == 16 * kDot / 3);
}

TEST_CASE("ET4000: banks of 64 KB and a byte for a dot", "[ega_vga]") {
  EgaVga::Config wanted = config(EgaVga::Kind::kEt4000);
  wanted.memory = 0x100000;
  Bench bench(wanted);
  Mode mode = kMode12;
  mode.sequencer[3] = 0x0E;
  mode.graphics[5] = 0x40;
  mode.crtc[0x13] = 0x50;
  mode.crtc[0x14] = 0x60;
  bench.set(mode);
  bench.card.write_port(0x3CD, 0x04);
  bench.card.write_memory(0xA0000, 123);
  bench.draw();
  constexpr int kAddress = 0x40000;
  CHECK(bench.dot(kAddress % 640, kAddress / 640) == 123);
  CHECK(bench.dot(kAddress % 640 + 1, kAddress / 640) == 0);
  CHECK(bench.card.read_memory(0xA0000) == 0);
  bench.card.write_port(0x3CD, 0x40);
  CHECK(bench.card.read_memory(0xA0000) == 123);
}

TEST_CASE("VGA: DAC reads follow write and increment through 6-bit components", "[ega_vga]") {
  Bench bench;
  bench.card.write_port(0x3C8, 6);
  bench.card.write_port(0x3C9, 63);
  bench.card.write_port(0x3C9, 32);
  bench.card.write_port(0x3C9, 16);

  bench.card.write_port(0x3C7, 6);
  CHECK(bench.card.read_port(0x3C7) == 3);
  // 63, 32 and 16 are already 6-bit values; the read advances from colour 6 to 7.
  CHECK(bench.card.read_port(0x3C9) == 63);
  CHECK(bench.card.read_port(0x3C9) == 32);
  CHECK(bench.card.read_port(0x3C9) == 16);
  bench.card.write_port(0x3C7, 6);
  CHECK(bench.card.read_port(0x3C9) == 63);
}

TEST_CASE("VGA: CRTC writes can be protected and then unlocked", "[ega_vga]") {
  Bench bench;
  bench.set(kMode3);
  bench.indexed(0x3D4, 0x11, 0x80);

  bench.indexed(0x3D4, 0x00, 0x55);
  bench.indexed(0x3D4, 0x07, 0x10);
  // With VR/bit 7 set, overflow bit 4 becomes 1 and the other overflow bits remain 0x0F.
  bench.card.write_port(0x3D4, 0x07);
  CHECK(bench.card.read_port(0x3D5) == 0x1F);
  bench.card.write_port(0x3D4, 0x00);
  CHECK(bench.card.read_port(0x3D5) == 0x5F);
  bench.card.write_port(0x3D4, 0x07);
  // In the protected state only overflow bit 4 is writable; its old value was 0.
  CHECK(bench.card.read_port(0x3D5) == 0x1F);

  bench.indexed(0x3D4, 0x11, 0x0E);
  bench.indexed(0x3D4, 0x00, 0x55);
  bench.card.write_port(0x3D4, 0x00);
  CHECK(bench.card.read_port(0x3D5) == 0x55);
}

TEST_CASE("VGA: a state half way through a field continues at the same pixels", "[ega_vga]") {
  Bench left;
  left.set(kMode13);
  left.card.write_memory(0xA0000, 200);
  left.card.write_memory(0xA0001, 17);
  const std::int64_t middle = left.card.field_ticks() / 2;
  left.card.run_to(middle);

  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  left.card.sync_state(writer);
  writer.finish();

  Bench right;
  auto reader = vitrine::emu::StateArchive::reader(state);
  right.card.sync_state(reader);
  reader.finish();

  left.card.run_to(left.card.field_ticks());
  right.card.run_to(right.card.field_ticks());

  CHECK(right.card.read_memory(0xA0000) == 200);
  CHECK(right.card.read_memory(0xA0001) == 17);
  CHECK(right.card.fields() == left.card.fields());
  const std::uint32_t left_pixel = left.card.video().row(kTop)[kBorder];
  const std::uint32_t right_pixel = right.card.video().row(kTop)[kBorder];
  CHECK(right_pixel == left_pixel);
}

namespace {

// The fifth access after four reads of the palette's mask is to the converter's own register.
void set_converter(Bench& bench, int value) {
  for (int knock = 0; knock < 4; ++knock) {
    (void)bench.card.read_port(0x3C6);
  }
  bench.card.write_port(0x3C6, static_cast<std::uint8_t>(value));
}

// Mode 13h with 320 dots of `bytes` bytes, four to a character, through the window on the whole memory.
void set_vis_mode(Bench& bench, int bytes) {
  Mode mode = kMode13;
  mode.crtc[0x13] = static_cast<std::uint8_t>(0x28 * bytes);
  bench.set(mode);
  bench.indexed(0x3D4, 0x30, 0x80);
  bench.indexed(0x3C4, 0x1F, 0x10);
  bench.indexed(0x3C4, 0x25, 0x40);
}

std::uint32_t shade(const Bench& bench, int x, int y) {
  return bench.card.video().row(kTop + y)[static_cast<std::size_t>(kBorder + x)] & 0xFFFFFF;
}

} // namespace

TEST_CASE("VIS: a byte for a dot, through two windows of 64 bytes' steps", "[ega_vga]") {
  Bench bench(EgaVga::Kind::kTandyVis);
  set_vis_mode(bench, 1);
  bench.card.write_memory(0xA0001, 17);
  bench.indexed(0x3C4, 0x19, 5); // the window for writing starts at the second row
  bench.card.write_memory(0xA0000, 200);
  bench.draw();
  CHECK(bench.dot(0, 0) == 0);
  CHECK(bench.dot(2, 0) == 17);
  CHECK(bench.dot(3, 1) == 17);
  CHECK(bench.dot(0, 2) == 200);
  CHECK(bench.card.read_memory(0xA0001) == 17); // the other one, still at the start
  bench.indexed(0x3C4, 0x1E, 3);
  CHECK(bench.card.read_memory(0xA0000) == 200);
}

TEST_CASE("VIS: with the dot clock halved a character has four bytes, and the picture is as wide", "[ega_vga]") {
  Bench bench(EgaVga::Kind::kTandyVis);
  set_vis_mode(bench, 1);
  bench.draw();
  const int width = bench.card.video().width;
  bench.indexed(0x3D4, 0x30, 0);
  bench.indexed(0x3C4, 0x01, 0x09);
  bench.card.write_memory(0xA0004, 17); // the second character's first
  bench.draw();
  bench.draw();
  CHECK(bench.card.video().width == width);
  CHECK(bench.dot(7, 0) == 0);
  CHECK(bench.dot(8, 0) == 17);
  CHECK(bench.dot(9, 0) == 17);
  CHECK(bench.dot(10, 0) == 0);
}

TEST_CASE("VIS: colours without a palette", "[ega_vga]") {
  Bench bench(EgaVga::Kind::kTandyVis);
  set_vis_mode(bench, 2);
  bench.card.write_memory(0xA0000, 0x00);
  bench.card.write_memory(0xA0001, 0xF8);
  set_converter(bench, 0xC0); // 5, 6 and 5 bits
  bench.draw();
  CHECK(shade(bench, 0, 0) == 0xFF0000);
  CHECK(shade(bench, 2, 0) == 0);
  set_converter(bench, 0x80); // 5 bits each: the top one isn't used
  bench.draw();
  CHECK(shade(bench, 0, 0) == 0xF70000);
}

TEST_CASE("VIS: YUV with the colour of two dots together", "[ega_vga]") {
  Bench bench(EgaVga::Kind::kTandyVis);
  set_vis_mode(bench, 1);
  const std::array<std::uint8_t, 4> pair = {40, 128, 200, 128}; // Y, U, Y, V: two greys
  for (std::uint32_t index = 0; index < pair.size(); ++index) {
    bench.card.write_memory(0xA0000 + index, pair[index]);
  }
  set_converter(bench, 0xC3);
  bench.draw();
  CHECK(shade(bench, 0, 0) == 0x282828);
  CHECK(shade(bench, 3, 0) == 0x282828);
  CHECK(shade(bench, 4, 0) == 0xC8C8C8);
}

TEST_CASE("VIS: two fields make an interlaced picture", "[ega_vga]") {
  Bench bench(EgaVga::Kind::kTandyVis);
  set_vis_mode(bench, 1);
  bench.indexed(0x3D4, 0x30, 0x90);
  bench.indexed(0x3D4, 0x09, 0x40); // a row is one line
  bench.card.write_memory(0xA0000, 200);
  bench.card.write_memory(0xA0000 + 320, 17);
  bench.draw();
  CHECK(bench.card.video().height == 800 + 2 * kTop);
  CHECK(bench.dot(0, 0) == 200);
  CHECK(bench.dot(0, 1) == 17);
  CHECK(bench.dot(0, 2) == 0);
}

} // namespace vitrine::devices

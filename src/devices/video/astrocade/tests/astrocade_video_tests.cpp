// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/astrocade/astrocade_video.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace {

using Video = vitrine::devices::AstrocadeVideo;

struct Fixture {
  std::array<std::uint8_t, Video::kRamSize> ram{};
  Video video{std::span(ram)};

  Fixture() { video.reset(); }
  [[nodiscard]] std::uint32_t pixel(int x, int y) const {
    return video.pixels()[static_cast<std::ptrdiff_t>(y) * Video::kPixels + x];
  }
};

constexpr int kFirstPixel = Video::kLeftBorder / Video::kDotWidth;
constexpr int kFirstLine = Video::kTopBorder;

} // namespace

TEST_CASE("Astrocade magic functions", "[astrocade_video]") {
  Fixture f;
  SECTION("a plain write") {
    f.video.magic_write(5, 0x9C);
    CHECK(f.ram[5] == 0x9C);
  }
  SECTION("shift carries pixels into the next byte") {
    f.video.write_port(Video::kMagic, 0x01);
    f.video.magic_write(0, 0xE4);
    f.video.magic_write(1, 0xE4);
    CHECK(f.ram[0] == 0x39);
    CHECK(f.ram[1] == 0x39);
    f.video.write_port(Video::kMagic, 0x01); // and starts afresh
    f.video.magic_write(2, 0xE4);
    CHECK(f.ram[2] == 0x39);
  }
  SECTION("shift by two") {
    f.video.write_port(Video::kMagic, 0x02);
    f.video.magic_write(0, 0x0F);
    f.video.magic_write(1, 0x00);
    CHECK(f.ram[0] == 0x00);
    CHECK(f.ram[1] == 0xF0);
  }
  SECTION("expand: the upper half first, two colours") {
    f.video.write_expand(0x0D); // a 0 becomes 1, a 1 becomes 3
    f.video.write_port(Video::kMagic, 0x08);
    f.video.magic_write(0, 0xA5);
    f.video.magic_write(1, 0xA5);
    CHECK(f.ram[0] == 0xDD);
    CHECK(f.ram[1] == 0x77);
  }
  SECTION("flop") {
    f.video.write_port(Video::kMagic, 0x40);
    f.video.magic_write(0, 0xE4);
    CHECK(f.ram[0] == 0x1B);
  }
  SECTION("rotate takes four bytes and gives four") {
    f.video.write_port(Video::kMagic, 0x04);
    const std::array<std::uint8_t, 4> block = {0xFF, 0x00, 0x00, 0x00}; // the top row
    for (int row = 0; row < 4; ++row) {
      f.video.magic_write(static_cast<std::uint16_t>(row * 40), block[static_cast<std::size_t>(row)]);
    }
    CHECK(f.ram[0] == 0x00); // nothing is written yet
    for (int row = 0; row < 4; ++row) {
      f.video.magic_write(static_cast<std::uint16_t>(row * 40), 0x55);
    }
    for (int row = 0; row < 4; ++row) { // a column at the right
      CHECK(f.ram[static_cast<std::size_t>(row * 40)] == 0x03);
    }
  }
  SECTION("OR, XOR and the intercept") {
    f.ram[0] = 0xC3;
    f.video.write_port(Video::kMagic, 0x10);
    f.video.magic_write(0, 0x41);
    CHECK(f.ram[0] == 0xC3);
    CHECK(f.video.read_port(Video::kIntercept) == 0x99); // the outer pixels
    CHECK(f.video.read_port(Video::kIntercept) == 0x00);
    f.video.write_port(Video::kMagic, 0x20);
    f.video.magic_write(0, 0xC0);
    CHECK(f.ram[0] == 0x03);
    f.video.magic_write(0, 0x30);
    CHECK(f.ram[0] == 0x33);
    CHECK(f.video.read_port(Video::kIntercept) == 0x01); // the last write hit nothing
  }
}

TEST_CASE("Astrocade picture", "[astrocade_video]") {
  Fixture f;
  // white for colour 3 on the right, for colour 1 on the left
  f.video.write_port(3, 0x07);
  f.video.write_port(5, 0x07);
  f.video.write_port(Video::kVerticalBlank, 204);
  f.video.write_port(Video::kBoundary, 20);
  f.ram[0] = 0x40;
  f.ram[39] = 0x03;
  f.ram[101 * 40] = 0x40;
  f.video.start_frame();
  f.video.run_to(Video::kFrameDots);
  const std::uint32_t black = f.pixel(0, 0);
  const std::uint32_t white = f.pixel(kFirstPixel, kFirstLine);
  CHECK(black != white);
  CHECK(f.pixel(kFirstPixel, kFirstLine + 1) == white);
  CHECK(f.pixel(kFirstPixel, kFirstLine + 2) == black);
  CHECK(f.pixel(kFirstPixel + 1, kFirstLine) == black);
  CHECK(f.pixel(kFirstPixel + 159, kFirstLine) == white);
  CHECK(f.pixel(kFirstPixel, kFirstLine + 203) == white);

  SECTION("the background below the blanking line") {
    f.video.write_port(Video::kVerticalBlank, 202);
    f.video.start_frame();
    f.video.run_to(Video::kFrameDots);
    CHECK(f.pixel(kFirstPixel, kFirstLine + 203) == black);
  }
  SECTION("a change shows from the beam on") {
    f.video.start_frame();
    f.video.run_to((kFirstLine + 100) * Video::kLineDots);
    f.video.write_port(4, 0x07);
    f.video.run_to(Video::kFrameDots);
    CHECK(f.pixel(kFirstPixel + 4, kFirstLine + 99) == black);
    CHECK(f.pixel(kFirstPixel + 4, kFirstLine + 100) == white);
  }
}

TEST_CASE("Astrocade interrupts", "[astrocade_video]") {
  Fixture f;
  f.video.write_port(Video::kFeedback, 0x5C);
  f.video.write_port(Video::kInterruptLine, 100);
  SECTION("one that waits") {
    f.video.write_port(Video::kInterruptMode, 0x08);
    f.video.line_end(kFirstLine + 99);
    CHECK_FALSE(f.video.interrupt());
    f.video.line_end(kFirstLine + 100);
    CHECK(f.video.interrupt());
    f.video.opcode_fetch();
    f.video.opcode_fetch();
    CHECK(f.video.interrupt());
    CHECK(f.video.vector() == 0x5C);
    f.video.acknowledge();
    CHECK_FALSE(f.video.interrupt());
  }
  SECTION("one that is discarded") {
    f.video.write_port(Video::kInterruptMode, 0x0C);
    f.video.line_end(kFirstLine + 100);
    f.video.opcode_fetch();
    CHECK(f.video.interrupt());
    f.video.opcode_fetch();
    CHECK_FALSE(f.video.interrupt());
  }
  SECTION("the light pen") {
    f.video.write_port(Video::kInterruptMode, 0x02);
    f.video.light_pen((kFirstLine + 50) * Video::kLineDots + Video::kLeftBorder + 80);
    CHECK(f.video.interrupt());
    CHECK(f.video.vector() == 0x50);
    CHECK(f.video.read_port(Video::kLightPenLine) == 50);
    CHECK(f.video.read_port(Video::kLightPenDot) == 48);
  }
  SECTION("both wait, whichever came first, and the line's goes first") {
    f.video.write_port(Video::kInterruptMode, 0x0A);
    f.video.light_pen((kFirstLine + 50) * Video::kLineDots + Video::kLeftBorder + 80);
    f.video.line_end(kFirstLine + 100);
    CHECK(f.video.vector() == 0x5C);
    f.video.acknowledge();
    CHECK(f.video.interrupt());
    CHECK(f.video.vector() == 0x50);
    f.video.acknowledge();
    CHECK_FALSE(f.video.interrupt());
  }
}

TEST_CASE("Astrocade video state", "[astrocade_video]") {
  Fixture f;
  f.video.write_port(Video::kMagic, 0x29);
  f.video.write_expand(0x0C);
  f.video.magic_write(0, 0xF0);
  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  f.video.sync_state(writer);
  f.video.magic_write(1, 0xF0);
  const std::uint8_t first = f.ram[1];
  f.ram[1] = 0;
  f.video.reset();
  auto reader = vitrine::emu::StateArchive::reader(saved);
  f.video.sync_state(reader);
  f.video.magic_write(1, 0xF0);
  CHECK(f.ram[1] == first);
}

TEST_CASE("Astrocade reset clears magic and interrupt registers", "[astrocade_video]") {
  Fixture f;
  f.video.write_port(Video::kFeedback, 0x5C);
  f.video.write_port(Video::kInterruptLine, 100);
  f.video.write_port(Video::kInterruptMode, 0x0C);
  f.video.line_end(kFirstLine + 100);
  REQUIRE(f.video.interrupt());

  f.video.reset();

  CHECK_FALSE(f.video.interrupt());
  CHECK(f.video.read_port(Video::kIntercept) == 0x00);
  f.video.magic_write(0, 0xE4);
  // Reset's plain magic mode writes 0xE4 unchanged.
  CHECK(f.ram[0] == 0xE4);
  f.video.light_pen((kFirstLine + 50) * Video::kLineDots + Video::kLeftBorder);
  CHECK_FALSE(f.video.interrupt());
}

TEST_CASE("Astrocade writing any interrupt register acknowledges both requests", "[astrocade_video]") {
  Fixture f;
  f.video.write_port(Video::kFeedback, 0x5C);
  f.video.write_port(Video::kInterruptMode, 0x0A);
  f.video.write_port(Video::kInterruptLine, 100);
  f.video.light_pen((kFirstLine + 50) * Video::kLineDots + Video::kLeftBorder + 80);
  f.video.line_end(kFirstLine + 100);
  REQUIRE(f.video.interrupt());

  f.video.write_port(Video::kInterruptLine, 101);

  CHECK_FALSE(f.video.interrupt());
}

TEST_CASE("Astrocade discarded pen interrupt lasts two instruction starts", "[astrocade_video]") {
  Fixture f;
  f.video.write_port(Video::kFeedback, 0xC7);
  // bit 0 asks for a discarded pen request and bit 1 enables the pen.
  f.video.write_port(Video::kInterruptMode, 0x03);
  f.video.light_pen((kFirstLine + 50) * Video::kLineDots + Video::kLeftBorder + 80);
  REQUIRE(f.video.interrupt());

  f.video.opcode_fetch();

  CHECK(f.video.interrupt());
  CHECK(f.video.vector() == 0xC0);
  f.video.opcode_fetch();
  CHECK_FALSE(f.video.interrupt());
}

TEST_CASE("Astrocade arcade pen-in-blanking mode raises a pen request", "[astrocade_video]") {
  Fixture f;
  f.video.write_port(Video::kFeedback, 0xC7);
  // bit 4 is the arcade-board-only pen enable while the beam is blanked.
  f.video.write_port(Video::kInterruptMode, 0x10);
  f.video.light_pen((kFirstLine + 50) * Video::kLineDots + Video::kLeftBorder + 80);

  CHECK(f.video.interrupt());
  CHECK(f.video.vector() == 0xC0);
  // The light pen reports an even line and the dot plus its eight-dot horizontal delay.
  CHECK(f.video.read_port(Video::kLightPenLine) == 50);
  CHECK(f.video.read_port(Video::kLightPenDot) == 48);
}

TEST_CASE("Astrocade rotate state resumes in a second video", "[astrocade_video]") {
  std::array<std::uint8_t, Video::kRamSize> first_ram{};
  std::array<std::uint8_t, Video::kRamSize> second_ram{};
  Video first{std::span(first_ram)};
  Video second{std::span(second_ram)};
  first.reset();
  second.reset();
  first.write_port(Video::kMagic, 0x04);
  second.write_port(Video::kMagic, 0x04);

  first.magic_write(0, 0xFF);
  first.magic_write(40, 0x00);
  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  first.sync_state(writer);

  // Restore only the video state; both RAM arrays remain zero before the remaining writes.
  auto reader = vitrine::emu::StateArchive::reader(saved);
  second.sync_state(reader);

  for (Video* video : {&first, &second}) {
    video->magic_write(static_cast<std::uint16_t>(80), 0x00);
    video->magic_write(static_cast<std::uint16_t>(120), 0x00);
  }
  for (int row = 0; row < 4; ++row) {
    const std::uint16_t address = static_cast<std::uint16_t>(row * 40);
    first.magic_write(address, 0x55);
    second.magic_write(address, 0x55);
  }

  for (int row = 0; row < 4; ++row) {
    const std::size_t address = static_cast<std::size_t>(row * 40);
    // The first input row's all-on column becomes pixel 3 in every output row.
    CHECK(first_ram[address] == 0x03);
    CHECK(second_ram[address] == first_ram[address]);
  }
}

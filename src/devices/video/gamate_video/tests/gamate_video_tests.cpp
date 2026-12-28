// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/gamate_video/gamate_video.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

using vitrine::devices::GamateVideo;

namespace {

// Puts one byte in one plane at a row and byte column through the port, as a program does.
void put(GamateVideo& video, int plane, int row, int column, std::uint8_t value) {
  video.write_register(GamateVideo::AddressHigh, static_cast<std::uint8_t>(row));
  video.write_register(GamateVideo::AddressLow, static_cast<std::uint8_t>((plane != 0 ? 0x80 : 0) | column));
  video.write_register(GamateVideo::Write, value);
}

std::array<std::uint32_t, GamateVideo::kWidth> line(const GamateVideo& video, int scanline) {
  std::array<std::uint32_t, GamateVideo::kWidth> pixels{};
  video.draw_line(scanline, pixels);
  return pixels;
}

} // namespace

TEST_CASE("Gamate video: the VRAM port steps by one or a row, one plane at a time", "[gamate_video]") {
  GamateVideo video;
  video.power_on();
  put(video, 0, 0, 0, 0x12);
  put(video, 1, 0, 0, 0x56);
  // Plane 0 at row 0, column 0 reads back; the address stepped on to column 1.
  video.write_register(GamateVideo::AddressHigh, 0);
  video.write_register(GamateVideo::AddressLow, 0);
  CHECK(video.read_data() == 0x12);
  // Plane 1's byte at the same row and column.
  video.write_register(GamateVideo::AddressHigh, 0);
  video.write_register(GamateVideo::AddressLow, 0x80);
  CHECK(video.read_data() == 0x56);
  CHECK(video.vram()[0x2000] == 0x56);

  // Bit 6 of the control steps the address by a row (32 bytes) instead of one.
  video.write_register(GamateVideo::Control, 0x40);
  video.write_register(GamateVideo::AddressHigh, 0);
  video.write_register(GamateVideo::AddressLow, 0);
  video.write_register(GamateVideo::Write, 0xAB); // row 0, column 0 in plane 0
  video.write_register(GamateVideo::Write, 0xCD); // row 1, column 0 in plane 0
  CHECK(video.vram()[0] == 0xAB);
  CHECK(video.vram()[0x20] == 0xCD);

  // The address is 13 bits: after the last row it comes round to the first (stepping by one again).
  video.write_register(GamateVideo::Control, 0x00);
  video.write_register(GamateVideo::AddressHigh, 0xFF);
  video.write_register(GamateVideo::AddressLow, 0x1F);
  video.write_register(GamateVideo::Write, 0xEE); // row 255, column 31, plane 0
  video.write_register(GamateVideo::Write, 0x77); // wraps to row 0, column 0, plane 0
  CHECK(video.vram()[0] == 0x77);
  CHECK(video.vram()[0xFF * 32 + 31] == 0xEE);
}

TEST_CASE("Gamate video: four tones from the two planes, swap and blank", "[gamate_video]") {
  GamateVideo video;
  video.power_on();
  video.write_register(GamateVideo::XScroll, 0);
  video.write_register(GamateVideo::YScroll, 0);
  put(video, 0, 0, 0, 0xF0); // 11110000
  put(video, 1, 0, 0, 0xCC); // 11001100
  const auto pixels = line(video, 0);
  const std::array<int, 8> values{3, 3, 1, 1, 2, 2, 0, 0};
  for (int x = 0; x < 8; ++x) {
    CHECK(pixels[static_cast<std::size_t>(x)] == GamateVideo::kTones[static_cast<std::size_t>(values[x])]);
  }
  for (int x = 8; x < GamateVideo::kWidth; ++x) {
    CHECK(pixels[static_cast<std::size_t>(x)] == GamateVideo::kTones[0]);
  }
  // Bit 4 of the control swaps the planes.
  video.write_register(GamateVideo::Control, 0x10);
  const auto swapped = line(video, 0);
  const std::array<int, 8> swapped_values{3, 3, 2, 2, 1, 1, 0, 0};
  for (int x = 0; x < 8; ++x) {
    CHECK(swapped[static_cast<std::size_t>(x)] == GamateVideo::kTones[static_cast<std::size_t>(swapped_values[x])]);
  }
  // Bit 7 blanks the data: every dot the brightest tone.
  video.write_register(GamateVideo::Control, 0x80);
  for (const std::uint32_t colour : line(video, 0)) {
    CHECK(colour == GamateVideo::kTones[0]);
  }
}

TEST_CASE("Gamate video: x and y scroll wrap, and window mode one pins the top rows", "[gamate_video]") {
  GamateVideo video;
  video.power_on();
  // A dot of value 3 at VRAM row 5, x 19 (byte 2, bit 4).
  put(video, 0, 5, 2, 0x10);
  put(video, 1, 5, 2, 0x10);
  video.write_register(GamateVideo::XScroll, 5);
  video.write_register(GamateVideo::YScroll, 3);
  // It shows at screen y = 5 - 3 = 2, x = 19 - 5 = 14.
  CHECK(line(video, 1)[14] == GamateVideo::kTones[0]);
  CHECK(line(video, 2)[14] == GamateVideo::kTones[3]);
  // The x scroll wraps at 256: with x scroll 250, VRAM x 19 shows at screen x = 19 + 256 - 250 = 25.
  video.write_register(GamateVideo::XScroll, 250);
  CHECK(line(video, 2)[25] == GamateVideo::kTones[3]);
  // The y scroll wraps at 200: with 190, row 5 shows at line 15.
  video.write_register(GamateVideo::YScroll, 190);
  CHECK(line(video, 14)[25] == GamateVideo::kTones[0]);
  CHECK(line(video, 15)[25] == GamateVideo::kTones[3]);
  // Window mode one (control bit 5): scanlines 0 to 15 show rows 0D0h to 0DFh with no x scroll.
  video.write_register(GamateVideo::XScroll, 5);
  video.write_register(GamateVideo::YScroll, 0);
  video.write_register(GamateVideo::Control, 0x20);
  put(video, 0, 0xD2, 0, 0x80); // row 0D2h, x 0, value 1
  const auto windowed = line(video, 2);
  CHECK(windowed[0] == GamateVideo::kTones[1]);
  CHECK(line(video, 16)[0] != GamateVideo::kTones[1]); // below the window it scrolls
  video.write_register(GamateVideo::Control, 0x00);
  CHECK(line(video, 2)[0] == GamateVideo::kTones[0]);
}

TEST_CASE("Gamate video: window mode two takes its fixed rows from the top of VRAM", "[gamate_video]") {
  GamateVideo video;
  video.power_on();
  video.write_register(GamateVideo::XScroll, 3);
  put(video, 0, 0xFE, 0, 0x80);
  put(video, 1, 0xFE, 0, 0x80); // value 3 at x 0
  put(video, 0, 0xFF, 0, 0x80); // value 1 at x 0
  // D6h leaves the last two of the eight rows: lines 0 and 1, from rows FEh and FFh, without the x scroll.
  video.write_register(GamateVideo::YScroll, 0xD6);
  CHECK(line(video, 0)[0] == GamateVideo::kTones[3]);
  CHECK(line(video, 1)[0] == GamateVideo::kTones[1]);
  put(video, 1, 2, 2, 0x10); // row 2, x 19
  CHECK(line(video, 2)[16] == GamateVideo::kTones[2]);
  // With D0h it is all eight, from row F8h.
  video.write_register(GamateVideo::YScroll, 0xD0);
  CHECK(line(video, 6)[0] == GamateVideo::kTones[3]);
  // C8h is the same as 0.
  video.write_register(GamateVideo::YScroll, 0xC8);
  CHECK(line(video, 2)[16] == GamateVideo::kTones[2]);
  CHECK(line(video, 5)[16] == GamateVideo::kTones[0]);
}

TEST_CASE("Gamate video: stopped, the glass keeps its picture", "[gamate_video]") {
  GamateVideo video;
  video.power_on();
  std::array<std::uint32_t, GamateVideo::kWidth> pixels{};
  pixels.fill(1);
  video.write_register(GamateVideo::Control, 0x01);
  video.draw_line(0, pixels);
  CHECK(pixels[0] == 1);
}

TEST_CASE("Gamate video: its state round-trips", "[gamate_video]") {
  GamateVideo video;
  video.power_on();
  video.write_register(GamateVideo::XScroll, 0x42);
  video.write_register(GamateVideo::YScroll, 0xD3);
  video.write_register(GamateVideo::Control, 0x30);
  put(video, 1, 0x21, 7, 0xA5);
  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  video.sync_state(writer);
  writer.finish();

  GamateVideo restored;
  restored.power_on();
  restored.write_register(GamateVideo::XScroll, 1);
  auto reader = vitrine::emu::StateArchive::reader(state);
  restored.sync_state(reader);
  reader.finish();
  CHECK(restored.vram()[0x2000 + 0x21 * 32 + 7] == 0xA5);
  CHECK(line(restored, 0) == line(video, 0));
  CHECK(line(restored, 100) == line(video, 100));
}

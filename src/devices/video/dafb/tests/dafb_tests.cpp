// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/dafb/dafb.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

using vitrine::devices::Dafb;

namespace {

constexpr std::uint32_t kBaseHigh = 0x00;
constexpr std::uint32_t kBaseLow = 0x04;
constexpr std::uint32_t kStride = 0x08;
constexpr std::uint32_t kSense = 0x1c;
constexpr std::uint32_t kScsi = 0x24;
constexpr std::uint32_t kMode = 0x100;
constexpr std::uint32_t kInterruptEnable = 0x104;
constexpr std::uint32_t kInterruptStatus = 0x108;
constexpr std::uint32_t kClearBlanking = 0x114;
constexpr std::uint32_t kCursorLine = 0x118;
constexpr std::uint32_t kPaletteAddress = 0x200;
constexpr std::uint32_t kPaletteData = 0x210;
constexpr std::uint32_t kPixelBus = 0x220;

void set_colour(Dafb& video, int entry, std::uint32_t colour) {
  video.write(kPaletteAddress, static_cast<std::uint32_t>(entry));
  video.write(kPaletteData, (colour >> 16) & 0xff);
  video.write(kPaletteData, (colour >> 8) & 0xff);
  video.write(kPaletteData, colour & 0xff);
}
std::vector<std::uint32_t> line(const Dafb& video, int row) {
  std::vector<std::uint32_t> pixels(static_cast<std::size_t>(video.raster().width));
  video.draw(row, pixels);
  return pixels;
}

} // namespace

TEST_CASE("DAFB: the picture at each depth, from its base and stride", "[dafb]") {
  Dafb video(Dafb::Monitor::kRgb13);
  for (int entry = 0; entry < 256; ++entry) {
    set_colour(video, entry, static_cast<std::uint32_t>(entry * 0x010203));
  }
  constexpr std::uint32_t kBase = 0x1040;
  constexpr std::uint32_t kRow = 0x400;
  video.write(kBaseHigh, kBase >> 9);
  video.write(kBaseLow, (kBase >> 5) & 0x0f);
  video.write(kStride, kRow >> 2);
  video.memory_write(kBase + 2 * kRow, 0x9c345678, 4);
  CHECK(line(video, 2)[0] == 0xff000000); // no picture until it is let through
  video.write(kMode, 0);
  struct Case {
    std::uint32_t bus; // the pixel bus register
    std::uint32_t first, second;
  };
  for (const Case& depth : {Case{0x00, 1, 0}, Case{0x08, 2, 1}, Case{0x10, 9, 12}, Case{0x18, 0x9c, 0x34}}) {
    CAPTURE(depth.bus);
    video.write(kPixelBus, depth.bus);
    const auto pixels = line(video, 2);
    CHECK(pixels[0] == (0xff000000 | depth.first * 0x010203));
    CHECK(pixels[1] == (0xff000000 | depth.second * 0x010203));
  }
  video.write(kPixelBus, 0x1c); // 32 bits
  CHECK(line(video, 2)[0] == 0xff345678);
}

TEST_CASE("DAFB: which monitor it is, by the three pins", "[dafb]") {
  const auto sense = [](Dafb::Monitor monitor, std::uint32_t driven_low) {
    Dafb video(monitor);
    video.write(kSense, 7 & ~driven_low);
    return video.read(kSense) & 7;
  };
  CHECK(sense(Dafb::Monitor::kRgb13, 0) == (6 ^ 7));
  CHECK(sense(Dafb::Monitor::kPortrait, 0) == (1 ^ 7));
  CHECK(sense(Dafb::Monitor::kRgb21, 0) == (0 ^ 7));
  CHECK(sense(Dafb::Monitor::kRgb16, 0) == (7 ^ 7));
  CHECK(sense(Dafb::Monitor::kRgb16, 4) != sense(Dafb::Monitor::kRgb16, 1));
}

TEST_CASE("DAFB: interrupts at the blanking and at a line of the program's", "[dafb]") {
  Dafb video(Dafb::Monitor::kRgb13);
  video.start_line(480);
  CHECK_FALSE(video.interrupt());
  video.write(kInterruptEnable, 5);
  video.write(kCursorLine, 100);
  video.start_line(100);
  CHECK(video.read(kInterruptStatus) == 4);
  video.start_line(480);
  CHECK(video.read(kInterruptStatus) == 5);
  video.write(kClearBlanking, 0);
  CHECK(video.read(kInterruptStatus) == 4);
  video.write(kInterruptEnable, 1);
  CHECK_FALSE(video.interrupt());
}

TEST_CASE("DAFB: the SCSI gate, and a monochrome monitor's palette", "[dafb]") {
  Dafb video(Dafb::Monitor::kPortrait);
  video.write(kScsi, 0x180);
  CHECK(video.scsi_read_waits());
  CHECK(video.scsi_write_waits());
  video.set_scsi_request(true);
  CHECK(video.read(kScsi) == 0x380);
  set_colour(video, 0, 0x112233);
  video.write(kMode, 0);
  CHECK(line(video, 0)[0] == 0xff333333); // on the blue output
}

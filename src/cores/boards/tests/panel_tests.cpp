// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The parts the single-board computers share: how bright the digits look, the drawn board, the KIM-1's tape receiver
// and the AIM 65's printer.

#include "cores/boards/aim_printer.h"
#include "cores/boards/kim_receiver.h"
#include "cores/boards/panel.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

using namespace vitrine::cores::boards;

} // namespace

TEST_CASE("Boards: a digit is as bright as the time it is lit", "[boards]") {
  constexpr int kFrame = 1000;
  LightMeter meter(4, 4);
  std::int64_t now = 0;
  for (int round = 0; round < 10; ++round) { // four digits in turn, each its own segment
    for (std::uint32_t digit = 0; digit < 4; ++digit) {
      meter.show(now, 1u << digit, 1u << digit);
      now += 25;
    }
  }
  meter.end_frame(now, kFrame);
  for (std::size_t digit = 0; digit < 4; ++digit) {
    CHECK(meter.level(digit, digit) == 255);
    CHECK(meter.level(digit, (digit + 1) % 4) == 0);
    CHECK(meter.visible(digit) == 1u << digit);
  }
  // half the time looks dimmer, and what is no longer lit fades away
  meter.show(now, 1, 1);
  now += 125;
  meter.show(now, 0, 0);
  now += 875;
  meter.end_frame(now, kFrame);
  CHECK(meter.level(0, 0) > 100);
  CHECK(meter.level(0, 0) < 200);
  CHECK(meter.level(1, 1) < 128);
  for (int frame = 0; frame < 12; ++frame) {
    now += kFrame;
    meter.end_frame(now, kFrame);
  }
  CHECK(meter.level(1, 1) == 0);
  meter.hold(2, 0x81); // a display with a memory of its own
  meter.end_frame(now + kFrame, kFrame);
  CHECK(meter.visible(2) == 0x81);
}

TEST_CASE("Boards: the panel lights digits and lamps, and shows keys pressed", "[boards]") {
  BoardPanel panel(400, 200, {20, 60, 30});
  panel.add_digit({{100, 80}, 60});
  panel.add_lamp({{200, 80}, 8});
  BoardPanel::Key key;
  key.control = "Key 1";
  key.x = 300;
  key.y = 60;
  key.width = 40;
  key.height = 40;
  key.label = "1";
  panel.add_key(key);
  panel.finish();

  const auto picture = [&panel](std::uint32_t segments, std::uint8_t lamp, bool down) {
    LightMeter meter(1, 1);
    meter.show(0, 1, segments);
    meter.end_frame(100, 100);
    panel.draw(meter, std::array<std::uint8_t, 1>{lamp}, {down});
    const auto view = panel.view();
    std::vector<std::uint32_t> pixels;
    for (int y = 0; y < view.height; ++y) {
      const auto* row = view.pixels + static_cast<std::ptrdiff_t>(y) * view.pitch;
      pixels.insert(pixels.end(), row, row + view.width);
    }
    return pixels;
  };
  const auto differences = [](const std::vector<std::uint32_t>& a, const std::vector<std::uint32_t>& b) {
    std::size_t count = 0;
    for (std::size_t at = 0; at < a.size(); ++at) {
      count += a[at] != b[at] ? 1 : 0;
    }
    return count;
  };
  const auto dark = picture(0, 0, false);
  CHECK(dark.size() == 400u * 200u);
  const auto one = differences(dark, picture(0x06, 0, false));
  const auto eight = differences(dark, picture(0x7F, 0, false));
  CHECK(one > 50);
  CHECK(eight > one * 2);
  CHECK(differences(dark, picture(0, 255, false)) > 50);
  CHECK(differences(dark, picture(0, 0, true)) > 50);
  CHECK(picture(0, 0, false) == dark);

  const auto keys = panel.picture_keys();
  REQUIRE(keys.size() == 1);
  CHECK(keys[0].control == "Key 1");
  CHECK(keys[0].x == 0.75f);
  CHECK(keys[0].width == 0.1f);
}

TEST_CASE("Boards: a raster's dots", "[boards]") {
  BoardPanel panel(64, 32, {0, 0, 0});
  BoardPanel::Raster raster;
  raster.x = 8;
  raster.y = 4;
  raster.columns = 8;
  raster.rows = 2;
  raster.scale_x = 2;
  raster.scale_y = 3;
  raster.ink = {255, 255, 255};
  raster.paper = {0, 0, 0};
  panel.add_raster(raster);
  panel.finish();
  panel.draw(LightMeter(1, 1), {}, {});
  panel.draw_raster(0, std::array<std::uint8_t, 2>{0x80, 0x01});
  const auto view = panel.view();
  const auto lit = [&view](int x, int y) {
    return (view.pixels[static_cast<std::ptrdiff_t>(y) * view.pitch + x] & 0xFFFFFF) != 0;
  };
  CHECK(lit(8, 4));
  CHECK(lit(9, 6));
  CHECK_FALSE(lit(10, 4));
  CHECK_FALSE(lit(8, 7));
  CHECK(lit(22, 7));
  CHECK(lit(23, 9));
  CHECK_FALSE(lit(22, 6));
}

TEST_CASE("Boards: the KIM-1's receiver tells 3700 from 2400 Hz", "[boards]") {
  KimReceiver receiver;
  std::int64_t now = 0;
  const auto waves = [&](int half, int count) {
    for (int wave = 0; wave < count; ++wave) {
      for (const bool level : {true, false}) {
        for (int cycle = 0; cycle < half; ++cycle) {
          receiver.sample(level, now++);
        }
      }
    }
  };
  waves(135, 9);
  CHECK_FALSE(receiver.low_tone());
  waves(208, 6);
  CHECK(receiver.low_tone());
  waves(135, 9);
  CHECK_FALSE(receiver.low_tone());
}

TEST_CASE("Boards: the AIM 65's printer burns dots while its motor turns", "[boards]") {
  AimPrinter printer;
  printer.begin_frame();
  int strobes = 0;
  bool strobe = false;
  for (int cycle = 0; cycle < 600'000; ++cycle) {
    printer.tick(true, 0x3FF);
    strobes += printer.strobe() != strobe ? 1 : 0;
    strobe = printer.strobe();
  }
  CHECK(strobes >= 90);
  printer.tick(false, 0);
  const auto paper = printer.paper();
  CHECK(std::ranges::any_of(paper, [](std::uint8_t dots) { return dots != 0; }));
  CHECK(printer.printed().size() % AimPrinter::kBytes == 0);
  CHECK_FALSE(printer.printed().empty());
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Drawings of liquid crystal displays, and segments that darken.

#include "devices/video/lcd_glass/lcd_glass.h"
#include "devices/video/lcd_glass/svg.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <numbers>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine::devices;

// The area of a shape with holes that run the other way.
double area_of(const SvgShape& shape) {
  double twice = 0;
  for (const auto& outline : shape.outlines) {
    for (std::size_t at = 0; at < outline.size(); ++at) {
      const SvgPoint& from = outline[at];
      const SvgPoint& to = outline[(at + 1) % outline.size()];
      twice += from.x * to.y - to.x * from.y;
    }
  }
  return std::abs(twice / 2);
}

std::vector<SvgShape> drawn(const std::string& body) {
  return read_svg("<?xml version=\"1.0\"?><svg viewBox=\"0 0 100 50\">" + body + "</svg>", 200, 100);
}

std::uint32_t at(const LcdGlass& glass, int x, int y) {
  return glass
      .picture()[static_cast<std::size_t>(y) * static_cast<std::size_t>(glass.width()) + static_cast<std::size_t>(x)];
}

constexpr LcdGlass::Colour kPaper{200, 200, 200};

} // namespace

TEST_CASE("An SVG drawing is read: shapes, their titles and their size", "[lcdglass]") {
  SECTION("a rectangle in a group, scaled to the size asked for") {
    const auto shapes = drawn("<g><title>1.2.3</title><rect x=\"10\" y=\"5\" width=\"20\" height=\"10\"/></g>");
    REQUIRE(shapes.size() == 1);
    CHECK(shapes[0].title == "1.2.3");
    CHECK(area_of(shapes[0]) == Catch::Approx(20 * 10 * 4));
    CHECK(shapes[0].outlines[0][0].x == Catch::Approx(20));
    CHECK(shapes[0].outlines[0][0].y == Catch::Approx(10));
  }
  SECTION("the nearest title counts") {
    const auto shapes = drawn("<g><title>out</title><g><title>in</title><rect width=\"1\" height=\"1\"/></g>"
                              "<path d=\"M0 0h1v1z\"/></g>");
    REQUIRE(shapes.size() == 2);
    CHECK(shapes[0].title == "in");
    CHECK(shapes[1].title == "out");
  }
  SECTION("curves") {
    const auto circle = drawn("<circle cx=\"50\" cy=\"25\" r=\"10\"/>");
    REQUIRE(circle.size() == 1);
    CHECK(area_of(circle[0]) == Catch::Approx(std::numbers::pi * 400).epsilon(0.01));
    const auto arcs = drawn("<path d=\"M40,25a10 10 0 0 1 20 0 10,10 0 01-20,0\"/>");
    REQUIRE(arcs.size() == 1);
    CHECK(area_of(arcs[0]) == Catch::Approx(std::numbers::pi * 400).epsilon(0.01));
    // a cubic whose area is known: three fifths of the box between its control points
    const auto cubic = drawn("<path d=\"M0 0C0 10 10 10 10 0Z\"/>");
    REQUIRE(cubic.size() == 1);
    CHECK(area_of(cubic[0]) == Catch::Approx(0.6 * 100 * 4).epsilon(0.02));
  }
  SECTION("numbers run into each other") {
    const auto shapes = drawn("<path d=\"m10.5.5l10-0v10h-1e1z\"/>");
    REQUIRE(shapes.size() == 1);
    CHECK(area_of(shapes[0]) == Catch::Approx(400));
    CHECK(shapes[0].outlines[0][0].x == Catch::Approx(21));
    CHECK(shapes[0].outlines[0][0].y == Catch::Approx(1));
  }
  SECTION("transforms, the outer one last") {
    const auto shapes = drawn("<g transform=\"translate(10,5)\"><rect transform=\"scale(2)\" x=\"1\" y=\"1\" "
                              "width=\"3\" height=\"2\"/></g>");
    REQUIRE(shapes.size() == 1);
    CHECK(area_of(shapes[0]) == Catch::Approx(6 * 4 * 4));
    CHECK(shapes[0].outlines[0][0].x == Catch::Approx((10 + 2) * 2));
  }
  SECTION("colours from attributes, a style and a class") {
    const auto shapes = drawn("<style><![CDATA[ .a{fill:#f00} .b { fill: #00ff00; fill-opacity: 0.5 } ]]></style>"
                              "<rect class=\"a\" width=\"1\" height=\"1\"/><rect class=\"b\" width=\"1\" height=\"1\"/>"
                              "<rect style=\"fill:#0000ff\" fill=\"#fff\" width=\"1\" height=\"1\"/>"
                              "<rect fill=\"none\" width=\"1\" height=\"1\"/>");
    REQUIRE(shapes.size() == 3);
    CHECK(shapes[0].colour == std::array<std::uint8_t, 3>{255, 0, 0});
    CHECK(shapes[1].colour == std::array<std::uint8_t, 3>{0, 255, 0});
    CHECK(shapes[1].alpha >= 127);
    CHECK(shapes[1].alpha <= 128);
    CHECK(shapes[2].colour == std::array<std::uint8_t, 3>{0, 0, 255});
  }
  SECTION("what is in defs isn't drawn") { CHECK(drawn("<defs><rect width=\"9\" height=\"9\"/></defs>").empty()); }
}

TEST_CASE("What isn't an SVG drawing is refused", "[lcdglass]") {
  CHECK_THROWS_AS(read_svg("", 10, 10), std::runtime_error);
  CHECK_THROWS_AS(read_svg("<html><body/></html>", 10, 10), std::runtime_error);
  CHECK_THROWS_AS(read_svg("<svg><rect width=\"1\" height=\"1\"/></svg>", 10, 10), std::runtime_error);
  // cut off in the middle, it is read as far as it goes
  CHECK_NOTHROW(read_svg("<svg viewBox=\"0 0 9 9\"><g><path d=\"M0 0h", 10, 10));
}

TEST_CASE("Segments darken over the paper, and what has no number is printed", "[lcdglass]") {
  LcdGlass glass(100, 50, {1, 2, 3});
  glass.add_pane("<svg viewBox=\"0 0 80 40\"><rect fill=\"white\" width=\"80\" height=\"40\"/>"
                 "<g><title>7</title><path fill-rule=\"evenodd\" d=\"M10 10h20v20h-20zM15 15h10v10h-10z\"/></g>"
                 "<rect x=\"60\" y=\"0\" width=\"10\" height=\"10\" fill=\"#ff0000\"/></svg>",
                 10, 5, 80, 40, kPaper, [](std::string_view title) { return title == "7" ? 7 : -1; });
  std::array<std::uint8_t, 8> darkness{};
  glass.draw(darkness);
  CHECK(at(glass, 0, 0) == 0xFF010203);
  CHECK(at(glass, 10, 5) == 0xFFC8C8C8);
  CHECK(at(glass, 22, 17) == 0xFFC8C8C8);
  CHECK(at(glass, 75, 10) == 0xFFC80000); // red over the paper

  darkness[7] = 255;
  glass.draw(darkness);
  CHECK(at(glass, 22, 17) == 0xFF000000);
  CHECK(at(glass, 30, 25) == 0xFFC8C8C8); // its hole
  CHECK(at(glass, 45, 25) == 0xFFC8C8C8);

  darkness[7] = 0;
  glass.set_ghost(51); // a fifth
  glass.draw(darkness);
  CHECK(at(glass, 22, 17) == 0xFFA0A0A0);
}

TEST_CASE("A printed scene is behind the segments, which darken it", "[lcdglass]") {
  LcdGlass glass(4, 1, {});
  glass.add_pane("<svg viewBox=\"0 0 4 1\"><g><title>0</title><rect x=\"2\" width=\"2\" height=\"1\"/></g></svg>", 0, 0,
                 4, 1, kPaper, [](std::string_view /*title*/) { return 0; });
  std::array<std::uint8_t, 1> darkness{0};
  glass.draw(darkness);
  const std::array<std::uint32_t, 4> scene{0xFFFF0000, 0xFF00FF00, 0xFF0000FF, 0xFF808080};
  glass.set_scenery({0, 0, 4, 1}, scene, {0, 0, 4, 1});
  glass.draw(darkness);
  for (int x = 0; x < 4; ++x) {
    CHECK(at(glass, x, 0) == scene[static_cast<std::size_t>(x)]);
  }
  darkness[0] = 255;
  glass.draw(darkness);
  CHECK(at(glass, 1, 0) == scene[1]);
  CHECK(at(glass, 2, 0) == 0xFF000000);
  CHECK(at(glass, 3, 0) == 0xFF000000);
  glass.show_scenery(false);
  glass.draw(darkness);
  CHECK(at(glass, 0, 0) == 0xFFC8C8C8);
  CHECK(at(glass, 2, 0) == 0xFF000000);
}

TEST_CASE("The case covers the glass round a printed scene, but no segment", "[lcdglass]") {
  LcdGlass glass(6, 1, {1, 2, 3});
  glass.add_pane("<svg viewBox=\"0 0 6 1\"><g><title>0</title><rect x=\"4\" width=\"1\" height=\"1\"/></g></svg>", 0, 0,
                 6, 1, kPaper, [](std::string_view /*title*/) { return 0; });
  constexpr std::uint32_t kCase = 0xFF010203;
  constexpr std::uint32_t kPrint = 0xFFFF0000;
  const std::array<std::uint32_t, 6> scene{kPrint, kPrint, kPrint, kPrint, kPrint, kPrint};
  const auto seen = glass.set_scenery({0, 0, 6, 1}, scene, {1, 0, 2, 1});
  CHECK(seen.x == 1);
  CHECK(seen.width == 4);
  CHECK(seen.height == 1);
  glass.draw(std::array<std::uint8_t, 1>{0});
  CHECK(glass.picture() == std::vector<std::uint32_t>{kCase, kPrint, kPrint, kPrint, kPrint, kCase});
}

TEST_CASE("An edge between two pixels covers half of each", "[lcdglass]") {
  LcdGlass glass(10, 10, {});
  glass.add_pane("<svg viewBox=\"0 0 10 10\"><title>0</title><path d=\"M2.5 2h3v3.5h-3z\"/></svg>", 0, 0, 10, 10,
                 kPaper, [](std::string_view /*title*/) { return 0; });
  const std::array<std::uint8_t, 1> dark{255};
  glass.draw(dark);
  const auto grey = [&](int x, int y) { return static_cast<int>(at(glass, x, y) & 0xFF); };
  CHECK(grey(1, 3) == 200);
  CHECK(std::abs(grey(2, 3) - 100) <= 2);
  CHECK(grey(3, 3) == 0);
  CHECK(std::abs(grey(5, 3) - 100) <= 2);
  CHECK(std::abs(grey(3, 5) - 100) <= 2);
  CHECK(grey(3, 6) == 200);
}

TEST_CASE("The liquid takes its time", "[lcdglass]") {
  LcdResponse response(2, 100);
  response.update(0, true);
  CHECK(response.darkness()[0] == 100);
  response.update(0, true);
  response.update(0, true);
  CHECK(response.darkness()[0] == 255);
  response.update(0, false);
  CHECK(response.darkness()[0] == 155);
  CHECK(response.darkness()[1] == 0);
  response.clear();
  CHECK(response.darkness()[0] == 0);
}

TEST_CASE("A fluorescent display's segments shine on dark glass", "[lcdglass]") {
  LcdGlass glass(10, 10, {});
  constexpr LcdGlass::Colour kGlass{10, 10, 10};
  glass.add_lit_pane("<svg viewBox=\"0 0 10 10\"><title>0</title><path fill=\"#00ff80\" d=\"M2 2h4v4h-4z\"/></svg>", 0,
                     0, 10, 10, kGlass, [](std::string_view /*title*/) { return 0; });
  std::array<std::uint8_t, 1> light{};
  glass.draw(light);
  CHECK(at(glass, 4, 4) == 0xFF0A0A0A);
  light[0] = 255;
  glass.draw(light);
  CHECK(at(glass, 4, 4) == 0xFF00FF80);
  CHECK(at(glass, 8, 8) == 0xFF0A0A0A);
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/screen_artwork/screen_artwork.h"

#include <catch2/catch_test_macros.hpp>
#include <miniz.h>

#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace vitrine;
using namespace vitrine::devices;

namespace {

using Bytes = std::vector<std::uint8_t>;

// A PNG picture of 0xAARRGGBB pixels.
Bytes png(int width, int height, const std::vector<std::uint32_t>& pixels) {
  Bytes rgba;
  for (const std::uint32_t pixel : pixels) {
    for (const int shift : {16, 8, 0, 24}) {
      rgba.push_back(static_cast<std::uint8_t>(pixel >> shift));
    }
  }
  std::size_t size = 0;
  void* file = tdefl_write_image_to_png_file_in_memory(rgba.data(), width, height, 4, &size);
  Bytes result(static_cast<std::uint8_t*>(file), static_cast<std::uint8_t*>(file) + size);
  mz_free(file);
  return result;
}

Bytes zip(const std::vector<std::pair<std::string, Bytes>>& files) {
  mz_zip_archive archive{};
  REQUIRE(mz_zip_writer_init_heap(&archive, 0, 0));
  for (const auto& [name, bytes] : files) {
    REQUIRE(mz_zip_writer_add_mem(&archive, name.c_str(), bytes.data(), bytes.size(), 6));
  }
  void* data = nullptr;
  std::size_t size = 0;
  REQUIRE(mz_zip_writer_finalize_heap_archive(&archive, &data, &size));
  Bytes result(static_cast<std::uint8_t*>(data), static_cast<std::uint8_t*>(data) + size);
  mz_zip_writer_end(&archive);
  mz_free(data);
  return result;
}

Bytes text(std::string_view words) { return {words.begin(), words.end()}; }

constexpr std::uint32_t kRed = 0xFFFF0000;
constexpr std::uint32_t kGreen = 0xFF00FF00;
constexpr std::uint32_t kBlue = 0xFF0000FF;
constexpr std::uint32_t kPaper = 0xFF808080;

} // namespace

TEST_CASE("The background behind a screen is cut out where the screen is", "[screen-artwork]") {
  // Four colours in a square of 4 by 4 units at (10, 10); the screen covers its right half
  const Bytes file = zip({{"DEFAULT.LAY", text(R"(<?xml version="1.0"?>
<!-- gnw_ball, by hand -->
<mamelayout version="2">
 <element name="Case"><image file="case.png"/></element>
 <element name="Back"><image file="Back.PNG"/></element>
 <element name="Lamp"><image file="case.png" state="1"/></element>
 <view name="Unit"><element ref="Case"><bounds x="0" y="0" width="40" height="40"/></element>
  <screen index="0"><bounds x="12" y="10" width="2" height="4"/></screen></view>
 <view name="Background Only"><element ref="Back"><bounds x="10" y="10" width="4" height="4"/></element>
  <element ref="Lamp"><bounds x="10" y="10" width="4" height="4"/></element>
  <screen index="0" blend="multiply"><bounds left="12" top="10" right="14" bottom="14"/></screen>
  <element ref="Case"><bounds x="0" y="0" width="40" height="40"/></element></view>
</mamelayout>)")},
                          {"back.png", png(2, 2, {kRed, kGreen, kBlue, 0x00FFFFFF})},
                          {"case.png", png(1, 1, {kRed})},
                          {"readme.txt", text("hello")}});
  const ScreenArtwork artwork(file);
  const auto picture = artwork.behind(0, 2, 2, kPaper);
  REQUIRE(picture);
  CHECK(picture->picture.pixels == std::vector<std::uint32_t>{kGreen, kGreen, kPaper, kPaper});
  CHECK_FALSE(artwork.behind(1, 2, 2, kPaper));
  CHECK(artwork.files_used() == std::vector<std::string>{"DEFAULT.LAY", "back.png"});
}

TEST_CASE("Two screens have each their own background, multiplied or with an older layout's words",
          "[screen-artwork]") {
  const auto layout = text(R"(<mamelayout version="2">
 <element name="l"><image file="l.png"/></element><element name="r"><image file="r.png"/></element>
 <view name="Old"><screen index="0"><bounds x="-~scr0width~" y="0" width="~scr0width~" height="~scr0height~"/></screen>
 <overlay element="l"><bounds x="-~scr0width~" y="0" width="~scr0width~" height="~scr0height~"/></overlay>
 <screen index="1"><bounds x="40" y="0" width="~scr1width~" height="~scr1height~"/></screen>
 <overlay element="r"><bounds x="40" y="0" width="~scr1width~" height="~scr1height~"/></overlay></view></mamelayout>)");
  const ScreenArtwork artwork(
      zip({{"default.lay", layout}, {"l.png", png(1, 1, {kRed})}, {"r.png", png(1, 1, {kBlue})}}));
  CHECK(artwork.behind(0, 1, 1, kPaper).value().picture.pixels.front() == kRed);
  CHECK(artwork.behind(1, 1, 1, kPaper).value().picture.pixels.front() == kBlue);
}

TEST_CASE("A case covers the glass round a background a little smaller", "[screen-artwork]") {
  const auto artwork_of = [](std::string_view width) {
    return ScreenArtwork(
        zip({{"default.lay", text("<mamelayout version=\"2\"><element name=\"b\"><image file=\"b.png\"/>"
                                  "</element><view name=\"v\"><element ref=\"b\"><bounds x=\"1\" y=\"0\" width=\"" +
                                  std::string(width) +
                                  "\" height=\"1\"/></element><screen index=\"0\">"
                                  "<bounds x=\"0\" y=\"0\" width=\"20\" height=\"1\"/></screen></view></mamelayout>")},
             {"b.png", png(1, 1, {kRed})}}));
  };
  const auto seen = artwork_of("18").behind(0, 20, 1, kPaper).value();
  CHECK(seen.covered.x == 1);
  CHECK(seen.covered.width == 18);
  CHECK(seen.picture.pixels[1] == kRed);
  CHECK(seen.picture.pixels[18] == kRed);
  CHECK(seen.picture.pixels[19] == kRed); // for a segment that lies a little outside
  const auto half = artwork_of("10").behind(0, 20, 1, kPaper).value();
  CHECK(half.covered.x == 1);
  CHECK(half.covered.width == 19); // bare to that side on purpose
}

TEST_CASE("A picture alone is stretched to the screen, and pixels are averaged", "[screen-artwork]") {
  const ScreenArtwork artwork(png(2, 1, {0xFFFF0000, 0xFF000000}));
  CHECK(artwork.behind(0, 1, 1, kPaper).value().picture.pixels.front() == 0xFF800000);
  CHECK(artwork.behind(0, 2, 2, kPaper).value().picture.pixels ==
        std::vector<std::uint32_t>{0xFFFF0000, 0xFF000000, 0xFFFF0000, 0xFF000000});
  CHECK(artwork.sheet("anything", 2, 1).value().pixels == std::vector<std::uint32_t>{0xFFFF0000, 0xFF000000});
}

TEST_CASE("A sheet lies where its view has it", "[screen-artwork]") {
  const auto layout = text(R"(<mamelayout version="2"><element name="armora"><image file="a.png"/></element>
 <view name="Armor"><screen index="0"><bounds x="5" y="0" width="1" height="4"/></screen>
 <collection name="c"><element ref="armora" blend="multiply"><bounds x="5" y="1" width="1" height="2"/></element>
 </collection></view></mamelayout>)");
  const ScreenArtwork artwork(zip({{"default.lay", layout}, {"a.png", png(1, 1, {0x3300FF00})}}));
  CHECK(artwork.sheet("ARMORA", 1, 4).value().pixels == std::vector<std::uint32_t>{0, 0x3300FF00, 0x3300FF00, 0});
  CHECK_FALSE(artwork.sheet("spike", 1, 4));
  CHECK(artwork.files_used().size() == 2);
}

TEST_CASE("A coloured sheet stains the light, is seen a little in the dark, and its ink hides the tube",
          "[screen-artwork]") {
  const ColourSheet sheet({3, 1, {0x3300FF00, 0xFF204060, 0x00FFFFFF}}, 50, 20);
  CHECK(sheet.fits(3, 1));
  CHECK_FALSE(sheet.fits(1, 3));
  REQUIRE(sheet.filters().size() == 3);
  CHECK(sheet.filters()[0] == LightFilter{{20, 256, 20}, {0, 51, 0}});
  CHECK(sheet.filters()[1] == LightFilter{{0, 0, 0}, {16, 32, 48}});
  CHECK(sheet.filters()[2] == LightFilter{});
}

TEST_CASE("What is no artwork is refused, and a layout says whose it is", "[screen-artwork]") {
  CHECK_THROWS_AS(ScreenArtwork(text("nothing of the kind")), std::runtime_error);
  CHECK_THROWS_AS(ScreenArtwork(zip({{"a.txt", text("x")}})), std::runtime_error);
  CHECK_THROWS_AS(ScreenArtwork(zip({{"a.lay", text("<html></html>")}})), std::runtime_error);
  CHECK_THROWS_AS(ScreenArtwork(zip({{"a.lay", text("<mamelayout><view name=")}})), std::runtime_error);
  CHECK(layout_mentions("<!-- GNW_Ball.lay -->", "gnw_ball"));
  CHECK_FALSE(layout_mentions("<!-- gnw_ballx --> gnw_ball", "gnw_ball"));
}

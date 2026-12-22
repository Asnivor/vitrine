// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "host/startup_screen.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <atomic>
#include <vector>

using namespace vitrine;

namespace {

emu::VideoView view_of(const std::vector<std::uint32_t>& pixels, int width) {
  emu::VideoView v;
  v.pixels = pixels.data();
  v.width = width;
  v.height = static_cast<int>(pixels.size()) / width;
  v.pitch = width;
  return v;
}

} // namespace

TEST_CASE("A start-up screen needs more than a border round nothing", "[host][startup]") {
  constexpr int w = 40;
  std::vector<std::uint32_t> pixels(w * 40, 0xFF000000);
  CHECK_FALSE(host::has_detail(view_of(pixels, w)));
  CHECK_FALSE(host::has_detail({}));
  for (int y = 8; y < 32; ++y) {
    std::fill_n(pixels.begin() + y * w + 8, 24, 0xFFFFFFFF);
  }
  CHECK_FALSE(host::has_detail(view_of(pixels, w)));
  for (int y = 12; y < 20; y += 2) {
    pixels[static_cast<std::size_t>(y * w + 12)] = 0xFF000000;  // a letter's worth of dots
  }
  CHECK(host::has_detail(view_of(pixels, w)));
}

TEST_CASE("A start-up screen needs more than an even grey of dots", "[host][startup]") {
  constexpr int w = 40;
  std::vector<std::uint32_t> pixels(w * 40, 0xFF000000);
  for (std::size_t i = 0; i < pixels.size(); i += 3) {
    pixels[i] = 0xFFFFFFFF;
  }
  CHECK_FALSE(host::has_detail(view_of(pixels, w)));
  std::fill_n(pixels.begin() + 20 * w + 10, 8, 0xFFFFFFFF);  // something on it
  CHECK(host::has_detail(view_of(pixels, w)));
}

TEST_CASE("The start-up screen is taken as a PNG, and can be cancelled", "[host][startup]") {
  const auto& factory = *cores::find_core("testcore");
  const emu::SettingsValues sync(factory.sync_schema());
  const auto screen = host::capture_startup_screen(factory, sync, {}, {.frames = 60});
  REQUIRE(screen.result == host::StartupScreen::Result::Shown);
  REQUIRE(screen.png.size() > 8);
  CHECK(static_cast<char>(screen.png[1]) == 'P');
  CHECK(screen.frame >= 1);
  CHECK(screen.frame <= 60);

  const std::atomic<bool> cancel{true};
  const auto cancelled = host::capture_startup_screen(factory, sync, {}, {}, &cancel);
  CHECK(cancelled.result == host::StartupScreen::Result::Cancelled);
  CHECK(cancelled.png.empty());
}

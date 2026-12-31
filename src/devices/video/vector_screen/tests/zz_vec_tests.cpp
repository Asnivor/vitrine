// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors



#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace oldv {

// What a beam did between two moments at which its course or its strength changed: a line, or a spot if it stood still.
struct BeamStroke {
  std::int32_t x0 = 0; // in the machine's units, with 0 in the middle of the tube
  std::int32_t y0 = 0; // and up positive
  std::int32_t x1 = 0;
  std::int32_t y1 = 0;
  std::int32_t light = 0; // the beam's strength times how long it took
};

// The face of a tube whose beam goes where the machine sends it. The light of a stroke is spread over its length, so
// that a slow line is brighter than a fast one, and over a round spot's profile. Where strokes meet, their light adds
// up. All in whole numbers, so that a picture is the same everywhere.
class VectorScreen {
public:
  static constexpr int kBaseWidth = 360; // the width, in dots, at which the light of a line is given

  // The tube's half width and height in the machine's units.
  VectorScreen(int half_width, int half_height) : half_width_(half_width), half_height_(half_height) {}

  void set_size(int width, int height);
  // Per cent; 100 is as the machine has it.
  void set_brightness(int percent) { brightness_ = percent; }

  void clear();
  // `colour` says how much of the light goes to red, green and blue, 256 being all.
  void draw(std::span<const BeamStroke> strokes, const std::array<int, 3>& colour, int percent);
  // Turns the light into a picture of `width` by `height` pixels.
  void develop(std::uint32_t* pixels, std::ptrdiff_t pitch) const;

  [[nodiscard]] int width() const { return width_; }
  [[nodiscard]] int height() const { return height_; }

private:
  void draw(const BeamStroke& stroke, const std::array<int, 3>& colour, int percent);
  void add(int x, int y, std::int64_t light, const std::array<int, 3>& colour);

  int half_width_;
  int half_height_;
  int width_ = 0;
  int height_ = 0;
  int brightness_ = 100;
  std::vector<std::uint32_t> light_; // three to a pixel, in 256ths
};

} // namespace oldv
// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors


#include <algorithm>
#include <cstdlib>
#include <limits>

namespace oldv {
namespace {

constexpr int kOne = 4096; // the tables' 1
constexpr int kSteps = 16; // to a standard deviation of the spot
constexpr int kReach = 56; // of them: 3.5 deviations, where the light ends

// The spot's profile across a line, from its middle.
constexpr std::array<std::int32_t, kReach + 1> kProfile = {
    4096, 4088, 4064, 4025, 3970, 3901, 3818, 3722, 3615, 3497, 3369, 3234, 3092, 2944, 2793, 2639, 2484, 2329, 2175,
    2024, 1875, 1731, 1592, 1458, 1330, 1208, 1094, 986,  886,  792,  706,  627,  554,  488,  428,  374,  326,  283,
    244,  210,  180,  154,  131,  111,  93,   78,   66,   55,   46,   38,   31,   25,   21,   17,   14,   11,   9};
// How much of it lies before a point, from 3.5 deviations behind to 3.5 ahead.
constexpr std::array<std::int32_t, 2 * kReach + 1> kBefore = {
    1,    1,    2,    2,    2,    3,    4,    4,    6,    7,    8,    10,   12,   15,   18,   21,   25,   30,   36,
    42,   50,   59,   69,   80,   93,   108,  125,  143,  164,  187,  213,  242,  274,  308,  346,  388,  433,  481,
    534,  590,  650,  714,  781,  853,  928,  1007, 1089, 1175, 1264, 1355, 1449, 1546, 1644, 1743, 1844, 1946, 2048,
    2150, 2252, 2353, 2452, 2550, 2647, 2741, 2832, 2921, 3007, 3089, 3168, 3243, 3315, 3382, 3446, 3506, 3562, 3615,
    3663, 3708, 3750, 3788, 3822, 3854, 3883, 3909, 3932, 3953, 3971, 3988, 4003, 4016, 4027, 4037, 4046, 4054, 4060,
    4066, 4071, 4075, 4078, 4081, 4084, 4086, 4088, 4089, 4090, 4092, 4092, 4093, 4094, 4094, 4094, 4095, 4095};

constexpr std::int64_t kSub = 256;      // parts of a pixel
constexpr std::int64_t kSpotTenths = 9; // a deviation, in tenths of a dot at the base width

[[nodiscard]] std::int64_t root(std::int64_t square) {
  std::int64_t result = 0;
  for (std::int64_t bit = std::int64_t{1} << 31; bit != 0; bit >>= 1) {
    const std::int64_t tried = result | bit;
    if (tried * tried <= square) {
      result = tried;
    }
  }
  return result;
}

[[nodiscard]] std::int32_t before(std::int64_t steps) {
  if (steps <= -kReach) {
    return 0;
  }
  return steps >= kReach ? kOne : kBefore[static_cast<std::size_t>(steps + kReach)];
}

} // namespace

void VectorScreen::set_size(int width, int height) {
  if (width == width_ && height == height_) {
    return;
  }
  width_ = width;
  height_ = height;
  light_.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3, 0);
}

void VectorScreen::clear() { std::ranges::fill(light_, 0u); }

void VectorScreen::draw(std::span<const BeamStroke> strokes, const std::array<int, 3>& colour, int percent) {
  for (const BeamStroke& stroke : strokes) {
    draw(stroke, colour, percent);
  }
}

void VectorScreen::add(int x, int y, std::int64_t light, const std::array<int, 3>& colour) {
  std::uint32_t* at =
      &light_[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x)) * 3];
  for (std::size_t part = 0; part < colour.size(); ++part) {
    constexpr std::int64_t kMost = std::numeric_limits<std::uint32_t>::max() / 2;
    at[part] = static_cast<std::uint32_t>(std::min(at[part] + light * colour[part] / 256, kMost));
  }
}

void VectorScreen::draw(const BeamStroke& stroke, const std::array<int, 3>& colour, int percent) {
  // To parts of a pixel, with down positive
  const auto across = [this](std::int64_t x) { return (x + half_width_) * width_ * kSub / (2 * half_width_); };
  const auto down = [this](std::int64_t y) { return (half_height_ - y) * height_ * kSub / (2 * half_height_); };
  const std::int64_t x0 = across(stroke.x0);
  const std::int64_t y0 = down(stroke.y0);
  const std::int64_t x1 = across(stroke.x1);
  const std::int64_t y1 = down(stroke.y1);
  const std::int64_t dx = x1 - x0;
  const std::int64_t dy = y1 - y0;
  const std::int64_t length = root(dx * dx + dy * dy);

  const std::int64_t deviation = std::max<std::int64_t>(kSpotTenths * kSub * width_ / (10 * kBaseWidth), 1);
  const std::int64_t reach = deviation * kReach / kSteps;
  const std::int64_t light = std::int64_t{stroke.light} * percent * brightness_ * kSub / 10'000;
  const bool spot = length < deviation / 4;
  // Its light on a dot of the base width: for a spot, that of a line whose length is its profile's area
  const std::int64_t spread = spot ? deviation * 5 / 2 : length;
  const std::int64_t dense = light * width_ * kSub / (spread * kBaseWidth);
  if (dense == 0) {
    return;
  }

  const auto pixel = [](std::int64_t part) { return static_cast<int>(part >> 8); };
  const bool steep = std::abs(dy) > std::abs(dx);
  const std::int64_t major0 = steep ? y0 : x0;
  const std::int64_t major1 = steep ? y1 : x1;
  const std::int64_t minor0 = steep ? x0 : y0;
  const std::int64_t major_step = steep ? dy : dx;
  const std::int64_t minor_step = steep ? dx : dy;
  const int majors = steep ? height_ : width_;
  const int minors = steep ? width_ : height_;
  // Across a slanting line its light reaches further along the other axis, at most by half as much again
  const std::int64_t minor_reach = spot ? reach : reach * length / std::max<std::int64_t>(std::abs(major_step), 1);

  const int first = std::max(pixel(std::min(major0, major1) - reach), 0);
  const int last = std::min(pixel(std::max(major0, major1) + reach), majors - 1);
  for (int major = first; major <= last; ++major) {
    const std::int64_t along = major * kSub + kSub / 2 - major0;
    const std::int64_t middle = minor0 + (spot || major_step == 0 ? 0 : along * minor_step / major_step);
    const int from = std::max(pixel(middle - minor_reach), 0);
    const int to = std::min(pixel(middle + minor_reach), minors - 1);
    for (int minor = from; minor <= to; ++minor) {
      const std::int64_t aside = minor * kSub + kSub / 2 - minor0;
      std::int64_t weight = 0;
      if (spot) {
        const std::int64_t far = root(along * along + aside * aside) * kSteps / deviation;
        weight = far <= kReach ? kProfile[static_cast<std::size_t>(far)] : 0;
      } else {
        const std::int64_t far = std::abs(aside * major_step - along * minor_step) / length * kSteps / deviation;
        if (far > kReach) {
          continue;
        }
        const std::int64_t passed = (along * major_step + aside * minor_step) / length;
        const std::int32_t part = before(passed * kSteps / deviation) - before((passed - length) * kSteps / deviation);
        weight = std::int64_t{kProfile[static_cast<std::size_t>(far)]} * part / kOne;
      }
      if (weight != 0) {
        add(steep ? minor : major, steep ? major : minor, dense * weight / kOne, colour);
      }
    }
  }
}

void VectorScreen::develop(std::uint32_t* pixels, std::ptrdiff_t pitch) const {
  // The brighter it is, the less does more light add: a fast line at full strength comes to 235 of 255.
  constexpr std::uint32_t kHalf = 35 * 256;
  const auto level = [](std::uint32_t light) {
    return std::min<std::uint32_t>(255, static_cast<std::uint32_t>(std::uint64_t{light} * 320 / (light + kHalf)));
  };
  const std::uint32_t* light = light_.data();
  for (int y = 0; y < height_; ++y) {
    std::uint32_t* row = pixels + y * pitch;
    for (int x = 0; x < width_; ++x, light += 3) {
      if ((light[0] | light[1] | light[2]) == 0) {
        row[x] = 0xFF000000u;
        continue;
      }
      // The phosphor's white is a little blue
      const std::uint32_t red = level(light[0]) * 232 / 255;
      const std::uint32_t green = level(light[1]) * 246 / 255;
      row[x] = 0xFF000000u | red << 16 | green << 8 | level(light[2]);
    }
  }
}

} // namespace oldv
#include "devices/video/vector_screen/vector_screen.h"
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdio>
#include <random>
using namespace vitrine;
TEST_CASE("vec", "[vec]") {
  for (int kind = 0; kind < 4; ++kind) {
  std::mt19937 r(1); oldv::VectorScreen a(16000, 20000); devices::VectorScreen b(16000, 20000);
  a.set_size(1440, 1800); b.set_size(1440, 1800);
  std::vector<oldv::BeamStroke> s; std::vector<devices::BeamStroke> t;
  for (int i = 0; i < 3000; ++i) { int x = int(r() % 30000) - 15000, y = int(r() % 30000) - 15000; int d = kind == 0 ? 0 : kind == 1 ? 200 : kind == 2 ? 2000 : 10000; oldv::BeamStroke k{}; k.x0 = x; k.y0 = y; k.x1 = x + (d ? int(r() % (2 * d)) - d : 0); k.y1 = y + (d ? int(r() % (2 * d)) - d : 0); k.light = 2000; s.push_back(k); devices::BeamStroke q{}; q.x0 = k.x0; q.y0 = k.y0; q.x1 = k.x1; q.y1 = k.y1; q.light = k.light; t.push_back(q); }
  std::array<int, 3> c{256, 256, 256};
  auto t0 = std::chrono::steady_clock::now(); a.draw(s, c, 100); auto t1 = std::chrono::steady_clock::now(); b.draw(t, c, 100); auto t2 = std::chrono::steady_clock::now();
  std::vector<std::uint32_t> p(1440 * 1800), q(1440 * 1800); a.develop(p.data(), 1440); auto t3 = std::chrono::steady_clock::now(); b.develop(q.data(), 1440); auto t4 = std::chrono::steady_clock::now();
  std::size_t bad = 0; for (std::size_t i = 0; i < p.size(); ++i) bad += p[i] != q[i];
  std::printf("kind %d old %.2f new %.2f ms, develop %.2f %.2f, bad %zu\n", kind, std::chrono::duration<double>(t1 - t0).count() * 1e3, std::chrono::duration<double>(t2 - t1).count() * 1e3, std::chrono::duration<double>(t3 - t2).count() * 1e3, std::chrono::duration<double>(t4 - t3).count() * 1e3, bad); CHECK(bad == 0);
  }
}

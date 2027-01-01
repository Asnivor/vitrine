// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/vector_screen/vector_screen.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>

namespace vitrine::devices {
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

// The glow, in cells of two dots at the base width: how far each average of it reaches, and its share of the light in
// 256ths. Set by eye after photographs, milder than they are, as a camera adds a glow of its own.
constexpr std::size_t kCloseGlow = 2; // a deviation of 5 dots
constexpr std::size_t kWideGlow = 8;  // and of 17
constexpr std::uint32_t kCloseShare = 38;
constexpr std::uint32_t kWideShare = 38;

// A picture's brightness for an amount of light. The brighter it is, the less does more light add: a fast line at full
// strength comes to 235 of 255.
constexpr std::uint32_t kBrightest = (1u << 22) - 1; // more light than this makes no difference
constexpr int kLevelShift = 4;
constexpr auto kLevel = [] {
  constexpr std::uint32_t kHalf = 35 * 256;
  std::array<std::uint8_t, 2200> levels{};
  for (std::uint32_t at = 0; at < levels.size(); ++at) {
    const std::uint32_t light = at << kLevelShift;
    levels[at] = static_cast<std::uint8_t>(std::min<std::uint32_t>(255, light * 320 / (light + kHalf)));
  }
  return levels;
}();

constexpr std::int64_t kSub = 256;      // parts of a pixel
constexpr std::int64_t kSpotTenths = 9; // a deviation, in tenths of a dot at the base width

// The whole part of a square root. (The square is far below 2^52, so the square root of floating point is at most rounded up
// to a whole number that it isn't.)
[[nodiscard]] std::int64_t root(std::int64_t square) {
  auto result = static_cast<std::int64_t>(std::sqrt(static_cast<double>(square)));
  if (result * result > square) {
    --result;
  }
  return result;
}

// A number that grows by the same amount from pixel to pixel, divided by a line's length each time: only the first is a
// division.
class Quotient {
public:
  Quotient(std::int64_t first, std::int64_t step, std::int64_t length)
      : length_(length), whole_(floor(first)), rest_(first - whole_ * length), step_whole_(floor(step)),
        step_rest_(step - step_whole_ * length) {}
  // Without what comes after the point.
  [[nodiscard]] std::int64_t get() const { return whole_ < 0 && rest_ != 0 ? whole_ + 1 : whole_; }
  void next() {
    whole_ += step_whole_;
    rest_ += step_rest_;
    if (rest_ >= length_) {
      rest_ -= length_;
      ++whole_;
    }
  }

private:
  [[nodiscard]] std::int64_t floor(std::int64_t value) const {
    return value >= 0 ? value / length_ : -((-value + length_ - 1) / length_);
  }

  std::int64_t length_;
  std::int64_t whole_, rest_, step_whole_, step_rest_;
};

[[nodiscard]] std::int32_t before(std::int64_t steps) {
  if (steps <= -kReach) {
    return 0;
  }
  return steps >= kReach ? kOne : kBefore[static_cast<std::size_t>(steps + kReach)];
}

// The average of 2 * kReach + 1 cells, along the rows and then down the columns. Three times over is nearly a Gaussian.
// The numbers are below 2^26, so that 32 bits hold 17 of them.
template <std::size_t kCells>
void blur(std::vector<std::uint32_t>& cells, std::vector<std::uint32_t>& scratch, std::vector<std::uint32_t>& sums,
          std::size_t across, std::size_t down) {
  constexpr std::uint32_t kWide = 2 * kCells + 1;
  for (int pass = 0; pass < 3; ++pass) {
    for (std::size_t y = 0; y < down; ++y) {
      const std::uint32_t* from = &cells[y * across];
      std::uint32_t* to = &scratch[y * across];
      std::uint32_t sum = 0;
      for (std::size_t x = 0; x < std::min(kCells, across); ++x) {
        sum += from[x];
      }
      for (std::size_t x = 0; x < across; ++x) {
        sum += x + kCells < across ? from[x + kCells] : 0;
        to[x] = sum / kWide;
        sum -= x >= kCells ? from[x - kCells] : 0;
      }
    }
    sums.assign(across, 0);
    const auto add = [&](std::size_t y) {
      const std::uint32_t* row = &scratch[y * across];
      for (std::size_t x = 0; x < across; ++x) {
        sums[x] += row[x];
      }
    };
    for (std::size_t y = 0; y < std::min(kCells, down); ++y) {
      add(y);
    }
    for (std::size_t y = 0; y < down; ++y) {
      if (y + kCells < down) {
        add(y + kCells);
      }
      std::uint32_t* to = &cells[y * across];
      for (std::size_t x = 0; x < across; ++x) {
        to[x] = sums[x] / kWide;
      }
      if (y >= kCells) {
        const std::uint32_t* row = &scratch[(y - kCells) * across];
        for (std::size_t x = 0; x < across; ++x) {
          sums[x] -= row[x];
        }
      }
    }
  }
}

} // namespace

void VectorScreen::set_size(int width, int height) {
  if (width == width_ && height == height_) {
    return;
  }
  width_ = width;
  height_ = height;
  steps_.clear();
  for (std::int64_t distance = 0; distance * kSteps / deviation() <= kReach; ++distance) {
    steps_.push_back(static_cast<std::uint8_t>(distance * kSteps / deviation()));
  }
  light_.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3, 0);
  cell_ = std::max(2 * width / kBaseWidth, 1);
  cells_across_ = std::max(width / cell_, 1);
  cells_down_ = std::max(height / cell_, 1);
  cell_at_.clear();
  cell_part_.clear();
  for (int x = 0; x < width; ++x) {
    const int place = std::max(2 * x + 1 - cell_, 0);
    const int at = std::min(place / (2 * cell_), cells_across_ - 1);
    cell_at_.push_back(static_cast<std::uint16_t>(at));
    cell_part_.push_back(static_cast<std::uint16_t>(place % (2 * cell_) * 256 / (2 * cell_)));
  }
}

// The standard deviation of the spot, in parts of a pixel.
std::int64_t VectorScreen::deviation() const {
  return std::max<std::int64_t>(kSpotTenths * kSub * width_ / (10 * kBaseWidth), 1);
}

void VectorScreen::clear() {
  std::ranges::fill(light_, 0u);
  coloured_ = false;
}

void VectorScreen::draw(std::span<const BeamStroke> strokes, const std::array<int, 3>& colour, int percent) {
  coloured_ = coloured_ || colour[0] != colour[1] || colour[1] != colour[2];
  for (const BeamStroke& stroke : strokes) {
    draw(stroke, colour, percent);
  }
}

void VectorScreen::add(int x, int y, std::int64_t light, const std::array<int, 3>& colour) {
  std::uint32_t* at =
      &light_[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x)) * 3];
  constexpr std::uint32_t kMost = std::numeric_limits<std::uint32_t>::max() / 2;
  const auto part_of = [light](int share) {
    return static_cast<std::uint32_t>(std::min<std::int64_t>(share == 256 ? light : light * share / 256, kMost));
  };
  at[0] = std::min(at[0] + part_of(colour[0]), kMost);
  at[1] = std::min(at[1] + part_of(colour[1]), kMost);
  at[2] = std::min(at[2] + part_of(colour[2]), kMost);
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

  const std::int64_t deviation = this->deviation();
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

  // A distance in the profile's steps, from the table.
  const auto steps = [this](std::int64_t distance) {
    const auto at = static_cast<std::size_t>(std::abs(distance));
    const int found = at < steps_.size() ? steps_[at] : kReach + 1;
    return distance < 0 ? -found : found;
  };
  const int first = std::max(pixel(std::min(major0, major1) - reach), 0);
  const int last = std::min(pixel(std::max(major0, major1) + reach), majors - 1);
  for (int major = first; major <= last; ++major) {
    const std::int64_t along = major * kSub + kSub / 2 - major0;
    const std::int64_t middle = minor0 + (spot || major_step == 0 ? 0 : along * minor_step / major_step);
    const int from = std::max(pixel(middle - minor_reach), 0);
    const int to = std::min(pixel(middle + minor_reach), minors - 1);
    const std::int64_t first_aside = from * kSub + kSub / 2 - minor0;
    if (spot) {
      for (int minor = from; minor <= to; ++minor) {
        const std::int64_t aside = first_aside + (minor - from) * kSub;
        const int far = steps(root(along * along + aside * aside));
        const std::int64_t weight = far <= kReach ? kProfile[static_cast<std::size_t>(far)] : 0;
        if (weight != 0) {
          add(steep ? minor : major, steep ? major : minor, dense * weight / kOne, colour);
        }
      }
      continue;
    }
    Quotient across_line(first_aside * major_step - along * minor_step, kSub * major_step, length);
    Quotient along_line(along * major_step + first_aside * minor_step, kSub * minor_step, length);
    for (int minor = from; minor <= to; ++minor, across_line.next(), along_line.next()) {
      const int far = std::abs(steps(across_line.get()));
      if (far > kReach) {
        continue;
      }
      const std::int64_t passed = along_line.get();
      const std::int32_t part = before(steps(passed)) - before(steps(passed - length));
      const std::int64_t weight = std::int64_t{kProfile[static_cast<std::size_t>(far)]} * part / kOne;
      if (weight != 0) {
        add(steep ? minor : major, steep ? major : minor, dense * weight / kOne, colour);
      }
    }
  }
}

// A glow in two parts, both of the light itself: one close to it and one far around, from light that wanders in the
// glass and the phosphor. It is so soft that a coarse grid does for it.
void VectorScreen::spread_glow() {
  const std::size_t parts = coloured_ ? 3 : 1;
  const auto across = static_cast<std::size_t>(cells_across_);
  const auto down = static_cast<std::size_t>(cells_down_);
  const std::size_t count = across * down;
  glow_light_.assign(count * 3, 0);
  close_.assign(count, 0);
  wide_.assign(count, 0);
  scratch_.assign(count, 0);
  if (glow_ == 0) {
    return;
  }
  constexpr std::uint32_t kMost = kBrightest;
  constexpr std::uint32_t kFiner = 16; // so that faint light isn't lost in the averages
  const auto cell = static_cast<std::size_t>(cell_);
  const auto width = static_cast<std::size_t>(width_);

  for (std::size_t part = 0; part < parts; ++part) {
    std::vector<std::uint32_t>& sums = sums_;
    for (std::size_t y = 0; y < down; ++y) {
      sums.assign(across, 0);
      for (std::size_t line = y * cell; line < (y + 1) * cell; ++line) {
        const std::uint32_t* light = &light_[line * width * 3 + part];
        for (std::size_t x = 0; x < across; ++x) {
          for (std::size_t dot = 0; dot < cell; ++dot, light += 3) {
            sums[x] += std::min(*light, kMost); // at most 36 of them
          }
        }
      }
      for (std::size_t x = 0; x < across; ++x) {
        close_[y * across + x] = sums[x] / static_cast<std::uint32_t>(cell * cell) * kFiner;
      }
    }
    std::ranges::copy(close_, wide_.begin());
    blur<kCloseGlow>(close_, scratch_, sums_, across, down);
    blur<kWideGlow>(wide_, scratch_, sums_, across, down);
    for (std::size_t at = 0; at < count; ++at) {
      const std::uint64_t light = std::uint64_t{close_[at]} * kCloseShare + std::uint64_t{wide_[at]} * kWideShare;
      glow_light_[at * parts + part] = static_cast<std::uint32_t>(
          std::min<std::uint64_t>(light * static_cast<std::uint64_t>(glow_) / (100 * 256 * kFiner), kMost));
    }
  }
}

template <bool kSheet>
void VectorScreen::develop_rows(std::uint32_t* pixels, std::ptrdiff_t pitch, std::span<const LightFilter> sheet) const {
  const std::size_t parts = coloured_ ? 3 : 1;
  const auto across = static_cast<std::size_t>(cells_across_);
  std::vector<std::uint32_t>& line = line_;
  line.assign((across + 1) * parts, 0);
  const std::uint32_t* light = light_.data();
  const LightFilter* filter = sheet.data();
  const bool pairs = cell_ >= 4; // where two dots are one at the base width
  for (int y = 0; y < height_; ++y) {
    // The glow along this row, between the two rows of cells that it lies between
    const int place = std::max(2 * y + 1 - cell_, 0);
    const auto above = static_cast<std::size_t>(std::min(place / (2 * cell_), cells_down_ - 1));
    const std::size_t below = std::min(above + 1, static_cast<std::size_t>(cells_down_ - 1));
    const auto past = static_cast<std::uint32_t>(place % (2 * cell_) * 256 / (2 * cell_));
    for (std::size_t at = 0; at < across * parts; ++at) {
      line[at] =
          (glow_light_[above * across * parts + at] * (256 - past) + glow_light_[below * across * parts + at] * past) >>
          8;
    }
    for (std::size_t part = 0; part < parts; ++part) {
      line[across * parts + part] = line[(across - 1) * parts + part];
    }
    std::uint32_t* row = pixels + y * pitch;
    for (std::size_t x = 0; x < static_cast<std::size_t>(width_); ++x, light += 3) {
      // Most of the picture is dark, and the glow changes so slowly that the second of two dark dots is as the first.
      if (pairs && (x & 1) != 0 && (light[0] | light[1] | light[2] | light[-3] | light[-2] | light[-1]) == 0) {
        if constexpr (kSheet) {
          if (filter[0] == filter[-1]) {
            row[x] = row[x - 1];
            ++filter;
            continue;
          }
        } else {
          row[x] = row[x - 1];
          continue;
        }
      }
      const std::uint32_t* glow = &line[cell_at_[x] * parts];
      const std::uint32_t past_cell = cell_part_[x];
      const auto seen = [&](std::size_t colour) {
        return (glow[colour] * (256 - past_cell) + glow[parts + colour] * past_cell) >> 8;
      };
      const std::uint32_t first = seen(0);
      const auto level = [&](std::size_t colour) {
        // The phosphor's white is a little blue
        constexpr std::array<std::uint32_t, 3> kWhite = {233, 247, 256};
        std::uint32_t lit = (parts == 1 ? first : seen(colour)) + std::min(light[colour], kBrightest);
        if constexpr (kSheet) {
          lit = lit * filter->through[colour] >> 8;
        }
        const std::uint32_t part =
            kLevel[std::min<std::uint32_t>(lit >> kLevelShift, kLevel.size() - 1)] * kWhite[colour] >> 8;
        if constexpr (kSheet) {
          return std::min<std::uint32_t>(part + filter->own[colour], 255);
        } else {
          return part;
        }
      };
      const std::uint32_t result = 0xFF000000u | level(0) << 16 | level(1) << 8 | level(2);
      row[x] = result;
      if constexpr (kSheet) {
        ++filter;
      }
    }
  }
}

void VectorScreen::develop(std::uint32_t* pixels, std::ptrdiff_t pitch, std::span<const LightFilter> sheet) {
  spread_glow();
  if (sheet.size() == static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_)) {
    develop_rows<true>(pixels, pitch, sheet);
  } else {
    develop_rows<false>(pixels, pitch, sheet);
  }
}

} // namespace vitrine::devices

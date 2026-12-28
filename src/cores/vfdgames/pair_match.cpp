// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/vfdgames/pair_match.h"

#include <array>
#include <cstddef>
#include <string>
#include <string_view>

namespace vitrine::cores::vfdgames {
namespace {

constexpr std::string_view kCyan = "#80fff7";
constexpr std::string_view kRed = "#ff4d21";

// Where the display has things: six columns by six rows of places for cards, a digit in each corner instead of one, and
// a bar of dashes above and below.
constexpr int kColumn = 102;
constexpr int kRow = 123;
constexpr int kLeft = 15;
constexpr int kTop = 53;
constexpr int kWide = 75;
constexpr int kHigh = 95;

class Page {
public:
  void rectangle(std::string_view colour, const std::string& title, int x, int y, int width, int height) {
    shape(colour, title,
          "<rect x=\"" + std::to_string(x) + "\" y=\"" + std::to_string(y) + "\" width=\"" + std::to_string(width) +
              "\" height=\"" + std::to_string(height) + "\"/>");
  }
  // A frame, so that what is inside it shows as well.
  void frame(std::string_view colour, const std::string& title, int x, int y, int width, int height, int thick) {
    rectangle(colour, title, x, y, width, thick);
    rectangle(colour, title, x, y + height - thick, width, thick);
    rectangle(colour, title, x, y + thick, thick, height - 2 * thick);
    rectangle(colour, title, x + width - thick, y + thick, thick, height - 2 * thick);
  }
  [[nodiscard]] std::string take() {
    return "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 615 816\">" + text_ + "</svg>";
  }

private:
  void shape(std::string_view colour, const std::string& title, const std::string& what) {
    text_ += "<g fill=\"";
    text_ += colour;
    text_ += "\"><title>" + title + "</title>" + what + "</g>\n";
  }
  std::string text_;
};

// The digits 1 to 4 out of bars: top, upper left, upper right, middle, lower left, lower right, bottom.
void digit(Page& page, const std::string& title, int number, int x, int y) {
  constexpr std::array<unsigned, 5> kBars = {0, 0b0100100, 0b1011101, 0b1101101, 0b0101110};
  constexpr int kThick = 12;
  constexpr int kAcross = 48;
  constexpr int kDown = 38;
  const unsigned bars = kBars[static_cast<std::size_t>(number)];
  const int left = x + (kWide - kAcross) / 2;
  const auto bar = [&](unsigned bit, int bar_x, int bar_y, bool lying) {
    if ((bars >> bit & 1) != 0) {
      page.rectangle(kCyan, title, bar_x, bar_y, lying ? kAcross : kThick, lying ? kThick : kDown);
    }
  };
  bar(0, left, y, true);
  bar(1, left, y + 6, false);
  bar(2, left + kAcross - kThick, y + 6, false);
  bar(3, left, y + 41, true);
  bar(4, left, y + 47, false);
  bar(5, left + kAcross - kThick, y + 47, false);
  bar(6, left, y + 82, true);
}

} // namespace

std::string pair_match_drawing() {
  Page page;
  const auto title = [](int grid, int plate) { return std::to_string(grid) + "." + std::to_string(plate); };
  for (int row = 0; row < 6; ++row) {
    const int grid = 5 - row;
    const int y = kTop + row * kRow;
    for (int column = 0; column < 6; ++column) {
      const int x = kLeft + column * kColumn;
      const int plate = 10 - 2 * column; // the frame's; the card's is the next
      const bool corner = (row == 0 || row == 5) && (column == 0 || column == 5);
      if (corner) {
        digit(page, title(grid, column == 0 ? 11 : 1), (row == 0 ? 1 : 3) + (column == 0 ? 0 : 1), x, y);
        continue;
      }
      page.frame(kCyan, title(grid, plate), x, y, kWide, kHigh, 7);
      page.rectangle(kRed, title(grid, plate + 1), x + 13, y + 16, kWide - 26, kHigh - 32);
    }
  }
  for (int column = 0; column < 6; ++column) {
    for (int dash = 0; dash < 3; ++dash) {
      const int x = kLeft + column * kColumn;
      page.rectangle(kCyan, title(5, 10), x, 11 + dash * 12, kWide, 8);
      page.rectangle(kRed, title(0, 10), x, 773 + dash * 12, kWide, 8);
    }
  }
  return page.take();
}

} // namespace vitrine::cores::vfdgames

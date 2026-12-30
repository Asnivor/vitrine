// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/odyssey/overlay.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace vitrine::cores::odyssey {
namespace {

constexpr std::uint32_t kChalk = 0x98b5a2;
constexpr std::uint32_t kRust = 0xd06038;
constexpr std::uint32_t kGold = 0xd99a41;
constexpr std::uint32_t kBlue = 0x4289ab;

// Original playing guides on a 640 by 480 canvas. Rasterise only when the sheet changes.
class Sheet {
public:
  Sheet(std::span<std::uint32_t> pixels, int width, int height) : pixels_(pixels), width_(width), height_(height) {}

  void box(int left, int top, int right, int bottom, std::uint32_t colour) {
    for (int y = std::max(0, top * height_ / 480); y < std::min(height_, bottom * height_ / 480); ++y) {
      for (int x = std::max(0, left * width_ / 640); x < std::min(width_, right * width_ / 640); ++x) {
        pixels_[y * width_ + x] = colour;
      }
    }
  }

  void line(int x, int y, int end_x, int end_y, std::uint32_t colour = kChalk) {
    const int length = std::max({1, std::abs(end_x - x), std::abs(end_y - y)});
    for (int i = 0; i <= length; ++i) {
      const int left = x + (end_x - x) * i / length;
      const int top = y + (end_y - y) * i / length;
      box(left - 1, top - 1, left + 2, top + 2, colour);
    }
  }

  void frame(int x, int y, int right, int bottom, std::uint32_t colour = kChalk) {
    line(x, y, right, y, colour);
    line(right, y, right, bottom, colour);
    line(right, bottom, x, bottom, colour);
    line(x, bottom, x, y, colour);
  }

  void ring(int x, int y, int radius, std::uint32_t colour) {
    for (int i = 0; i < 720; ++i) {
      const double angle = i * std::numbers::pi / 360;
      const int left = x + static_cast<int>(radius * std::cos(angle));
      const int top = y + static_cast<int>(radius * std::sin(angle));
      box(left - 1, top - 1, left + 2, top + 2, colour);
    }
  }

  void number(int x, int y, int value) {
    constexpr int kSegments[] = {63, 6, 91, 79, 102, 109, 125, 7, 127, 111};
    if (value >= 10) {
      number(x - 12, y, value / 10);
    }
    const int mask = kSegments[value % 10];
    constexpr int kEnds[][4] = {{0, 0, 8, 0},  {8, 0, 8, 8}, {8, 8, 8, 16}, {0, 16, 8, 16},
                                {0, 8, 0, 16}, {0, 0, 0, 8}, {0, 8, 8, 8}};
    for (int i = 0; i < 7; ++i) {
      if ((mask & (1 << i)) != 0) {
        const auto& segment = kEnds[i];
        line(x + segment[0], y + segment[1], x + segment[2], y + segment[3], kGold);
      }
    }
  }

private:
  std::span<std::uint32_t> pixels_;
  int width_, height_;
};

} // namespace

void draw_overlay(std::string_view game, std::span<std::uint32_t> film, int width, int height) {
  std::ranges::fill(film, 0);
  Sheet sheet(film, width, height);
  if (game == "off") {
    return;
  }
  if (game == "table" || game == "tennis") {
    sheet.box(36, 56, 605, 425, 0x123a30);
    sheet.frame(36, 56, 604, 424);
    if (game == "tennis") {
      sheet.frame(36, 94, 604, 386);
      sheet.frame(150, 94, 490, 386);
      sheet.line(150, 240, 490, 240);
      sheet.line(320, 36, 320, 444, kGold);
    } else {
      sheet.line(36, 240, 604, 240);
    }
  } else if (game == "hockey") {
    sheet.box(35, 40, 605, 440, 0x142436);
    sheet.frame(35, 40, 605, 440);
    sheet.line(320, 40, 320, 440, kRust);
    sheet.ring(320, 240, 55, kBlue);
    for (int x : {130, 510}) {
      sheet.ring(x, 130, 32, kRust);
      sheet.ring(x, 350, 32, kRust);
      sheet.frame(x < 320 ? 10 : 570, 190, x < 320 ? 70 : 630, 290, kGold);
      sheet.line((x + 320) / 2, 40, (x + 320) / 2, 440, kBlue);
    }
  } else if (game == "football") {
    sheet.box(20, 60, 620, 420, 0x183822);
    sheet.frame(20, 60, 620, 420);
    for (int i = 0; i <= 10; ++i) {
      const int x = 70 + i * 50;
      sheet.line(x, 60, x, 420);
      sheet.number(x + 20, 80, 50 - std::abs(5 - i) * 10);
      for (int j = 1; j < 5; ++j) {
        sheet.line(x + j * 10, 215, x + j * 10, 225);
      }
    }
  } else if (game == "ski") {
    for (int i = 0; i < 8; ++i) {
      const int x = 110 + (i * 169) % 370;
      for (int post : {x, x + 94}) {
        sheet.line(post, 25 + 58 * i, post, 55 + 58 * i);
        sheet.box(post, 25 + 58 * i, post + 22, 38 + 58 * i, i % 2 == 0 ? kRust : kBlue);
      }
      sheet.number(x - 25, 35 + 58 * i, i + 1);
    }
  } else if (game == "simon") {
    for (int x : {160, 480}) {
      sheet.ring(x, 86, 45, kGold);
      sheet.line(x, 132, x, 265);
      for (int side : {-1, 1}) {
        sheet.line(x, 160, x + side * 110, 210, kBlue);
        sheet.ring(x + side * 110, 210, 21, kRust);
        sheet.line(x, 265, x + side * 70, 415);
        sheet.ring(x + side * 70, 415, 22, kGold);
        sheet.ring(x + side * 18, 78, 6, kBlue);
      }
    }
  } else if (game == "cat") {
    sheet.frame(24, 24, 616, 456, kGold);
    for (int i = 1; i < 10; ++i) {
      const int gap = 56 + i * 113 % 298;
      sheet.line(24 + i * 59, 24, 24 + i * 59, gap, kBlue);
      sheet.line(24 + i * 59, gap + 72, 24 + i * 59, 456, kBlue);
    }
    sheet.ring(584, 412, 20, kGold);
  } else if (game == "house") {
    sheet.line(48, 150, 320, 22, kRust);
    sheet.line(320, 22, 592, 150, kRust);
    sheet.frame(60, 150, 580, 454);
    for (int i = 0; i < 12; ++i) {
      const int x = 74 + i % 4 * 130;
      const int y = 162 + i / 4 * 102;
      sheet.frame(x, y, x + 100, y + 76, kBlue);
      sheet.number(x + 44, y + 30, i + 1);
    }
  } else if (game == "sub") {
    sheet.box(0, 135, 640, 480, 0x09253b);
    for (int i = 0; i < 16; ++i) {
      sheet.line(i * 40, 135, i * 40 + 20, 145, kBlue);
      sheet.line(i * 40 + 20, 145, i * 40 + 40, 135, kBlue);
    }
    for (int radius : {45, 115, 185}) {
      sheet.ring(320, 325, radius, kBlue);
    }
    sheet.line(320, 165, 320, 465, kRust);
    sheet.line(108, 325, 532, 325, kRust);
  } else if (game == "roulette") {
    for (int radius : {92, 186, 225}) {
      sheet.ring(320, 240, radius, kChalk);
    }
    for (int i = 0; i < 37; ++i) {
      const double angle = i * 2 * std::numbers::pi / 37;
      const auto x = [&](int radius) { return 320 + static_cast<int>(radius * std::cos(angle)); };
      const auto y = [&](int radius) { return 240 + static_cast<int>(radius * std::sin(angle)); };
      sheet.line(x(92), y(92), x(186), y(186), i % 2 == 0 ? kRust : kBlue);
      sheet.number(x(205), y(205) - 8, i);
    }
  } else if (game == "analogic") {
    for (int i = 0; i < 49; ++i) {
      const int x = 40 + i % 7 * 80;
      const int y = 30 + i / 7 * 60;
      sheet.frame(x, y, x + 80, y + 60, kBlue);
      sheet.number(x + 37, y + 22, (i * 7 + i / 7 * 3) % 10);
    }
  } else if (game == "states") {
    // A tile map. The numbers are the states in alphabetical order.
    constexpr int kMap[][12] = {
        {2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 19},           {47, 26, 34, 23, 49, 22, 0, 0, 0, 45, 29, 0},
        {37, 12, 41, 15, 13, 14, 35, 38, 32, 21, 39, 0}, {5, 28, 50, 27, 25, 17, 48, 46, 20, 30, 7, 0},
        {0, 44, 6, 16, 4, 42, 33, 8, 0, 0, 0, 0},        {0, 3, 31, 36, 18, 24, 1, 40, 0, 0, 0, 0},
        {11, 0, 0, 43, 0, 0, 10, 9, 0, 0, 0, 0}};
    for (int row = 0; row < 7; ++row) {
      for (int col = 0; col < 12; ++col) {
        const int state = kMap[row][col];
        if (state != 0) {
          const int x = 20 + col * 50;
          const int y = 42 + row * 56;
          sheet.frame(x, y, x + 48, y + 54, kBlue);
          sheet.number(x + 23, y + 18, state);
        }
      }
    }
  }
}

} // namespace vitrine::cores::odyssey

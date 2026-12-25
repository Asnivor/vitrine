// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/cpm/mono_screen.h"

#include <algorithm>
#include <string>

namespace vitrine::cores::cpm {

namespace {

constexpr std::uint32_t kOpaque = 0xFF000000;
constexpr std::uint32_t kGreen = 0x40FF60;
constexpr std::uint32_t kWhite = 0xE8F0FF;
constexpr std::uint32_t kAmber = 0xFFB000;
constexpr std::uint32_t kDimPercent = 55;

// The width and height that a picture of 4 by 3 is shown at, without its border.
constexpr int kShownWidth = 640;
constexpr int kShownHeight = 480;

std::uint32_t shade(std::uint32_t colour, std::uint32_t percent) {
  std::uint32_t out = kOpaque;
  for (int shift = 0; shift < 24; shift += 8) {
    out |= ((colour >> shift & 0xFF) * percent / 100) << shift;
  }
  return out;
}

} // namespace

void add_phosphor_setting(emu::SettingsSchema& schema, std::string_view own) {
  schema.add_enum("phosphor", "Screen", "The colour of the screen's phosphor.", std::string(own),
                  {{"Green", "Green"}, {"White", "White"}, {"Amber", "Amber"}});
}

MonoScreen::MonoScreen(int width, int height, int border_x, int border_y)
    : width_(width), height_(height), border_x_(border_x), border_y_(border_y) {
  set_phosphor("Green");
  pixels_.assign(static_cast<std::size_t>(view_width()) * static_cast<std::size_t>(height_ + 2 * border_y_), kOpaque);
}

void MonoScreen::set_phosphor(std::string_view name) {
  const auto colour = name == "White" ? kWhite : name == "Amber" ? kAmber : kGreen;
  inks_ = {kOpaque, shade(colour, kDimPercent), shade(colour, 100)};
}

void MonoScreen::clear_line(int y) { std::fill_n(line(y), width_, inks_[kDark]); }

emu::VideoView MonoScreen::view() const {
  const int view_height = height_ + 2 * border_y_;
  return emu::VideoView{pixels_.data(),
                        view_width(),
                        view_height,
                        view_width(),
                        view_width() * kShownWidth / width_,
                        view_height * kShownHeight / height_};
}

} // namespace vitrine::cores::cpm
